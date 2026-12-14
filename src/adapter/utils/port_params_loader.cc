/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include "adapter/utils/port_params_loader.h"

#include <cctype>
#include <cstdlib>
#include <exception>
#include <initializer_list>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

#include <adapter/logging/logger.h>

namespace ubsim {
namespace {

std::string Trim(const std::string& input)
{
    // 去掉首尾空白，避免环境变量中的额外空格影响解析。
    size_t start = 0;
    while (start < input.size() && std::isspace(static_cast<unsigned char>(input[start]))) {
        ++start;
    }
    size_t end = input.size();
    while (end > start && std::isspace(static_cast<unsigned char>(input[end - 1]))) {
        --end;
    }
    return input.substr(start, end - start);
}

bool ParseBoolMode(const std::string& value, SyncMode* out)
{
    // 兼容字符串与数字布尔风格，便于不同拓扑/脚本生成器接入。
    if (value == "required" || value == "1" || value == "true") {
        *out = SyncMode::kRequired;
        return true;
    }
    if (value == "disabled" || value == "0" || value == "false") {
        *out = SyncMode::kDisabled;
        return true;
    }
    return false;
}

struct RequiredFields {
    bool hasName = false;
    bool hasEndpoint = false;
    bool hasMode = false;
    bool hasEntrySize = false;
    bool hasQueueEntries = false;
    bool hasLinkLatency = false;
    bool hasSyncInterval = false;
    bool hasSyncMode = false;

    bool allPresent() const
    {
        return hasName && hasEndpoint && hasMode && hasEntrySize && hasQueueEntries && hasLinkLatency &&
               hasSyncInterval && hasSyncMode;
    }
};

bool ParseUInt64(const std::string& value, uint64_t* out)
{
    try {
        *out = std::stoull(value);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

bool ParseToken(const std::string& token, std::string* key, std::string* value)
{
    // 每个 token 期望为 key=value 形式。
    const auto trimmed = Trim(token);
    if (trimmed.empty()) {
        return false;
    }

    const size_t eq = trimmed.find('=');
    if (eq == std::string::npos) {
        LogError("PortParamsLoader", "malformed port token: {}", trimmed);
        return false;
    }

    *key = Trim(trimmed.substr(0, eq));
    *value = Trim(trimmed.substr(eq + 1));
    if (key->empty() || value->empty()) {
        LogError("PortParamsLoader", "malformed port token: {}", trimmed);
        return false;
    }
    return true;
}

bool IsAnyKey(const std::string& key, std::initializer_list<const char*> aliases)
{
    for (const char* alias : aliases) {
        if (key == alias) {
            return true;
        }
    }
    return false;
}

template <typename UInt>
bool ParseAndAssignUnsigned(const std::string& value, const char* fieldName, UInt* destination, bool* fieldPresent)
{
    uint64_t parsed = 0;
    if (!ParseUInt64(value, &parsed) || parsed > std::numeric_limits<UInt>::max()) {
        LogError("PortParamsLoader", "invalid {}: {}", fieldName, value);
        return false;
    }
    *destination = static_cast<UInt>(parsed);
    *fieldPresent = true;
    return true;
}

bool ApplyPortField(const std::string& key, const std::string& value, PortParams* params, RequiredFields* fields)
{
    // 将已解析字段写入 PortParams，并记录必填项是否出现。
    if (key == "name") {
        params->name = value;
        fields->hasName = true;
        return true;
    }
    if (key == "endpoint") {
        params->channel.zmqEndpoint = value;
        fields->hasEndpoint = true;
        return true;
    }
    if (key == "mode") {
        params->channel.zmqMode = value;
        fields->hasMode = true;
        return true;
    }
    if (IsAnyKey(key, {"queueEntryBytes", "entrySize", "entryBytes"})) {
        // 同一语义支持多种历史别名。
        return ParseAndAssignUnsigned(value, "queueEntryBytes", &params->channel.entrySize, &fields->hasEntrySize);
    }
    if (IsAnyKey(key, {"queueEntries", "entries"})) {
        return ParseAndAssignUnsigned(value, "queueEntries", &params->channel.queueEntries, &fields->hasQueueEntries);
    }
    if (key == "linkLatency") {
        return ParseAndAssignUnsigned(value, "linkLatency", &params->channel.linkLatency, &fields->hasLinkLatency);
    }
    if (key == "syncInterval") {
        return ParseAndAssignUnsigned(value, "syncInterval", &params->channel.syncInterval, &fields->hasSyncInterval);
    }
    if (IsAnyKey(key, {"syncMode", "syncMethod"})) {
        SyncMode mode = SyncMode::kDisabled;
        if (!ParseBoolMode(value, &mode)) {
            LogError("PortParamsLoader", "invalid syncMode: {}", value);
            return false;
        }
        params->channel.syncMode = mode;
        fields->hasSyncMode = true;
        return true;
    }
    return true;
}

bool ParsePortSpec(const std::string& spec, PortParams* out)
{
    // 解析单个端口规格：name=...,endpoint=...,mode=...
    PortParams params;
    RequiredFields fields;

    std::istringstream stream(spec);
    std::string token;
    while (std::getline(stream, token, ',')) {
        const auto trimmed = Trim(token);
        if (trimmed.empty()) {
            continue;
        }
        std::string key;
        std::string value;
        if (!ParseToken(trimmed, &key, &value)) {
            return false;
        }
        if (!ApplyPortField(key, value, &params, &fields)) {
            return false;
        }
    }

    if (!fields.allPresent()) {
        // 避免用默认值静默兜底，保证连接参数完整可追踪。
        LogError("PortParamsLoader", "missing required port fields in: {}", spec);
        return false;
    }
    if (params.channel.zmqMode != "bind" && params.channel.zmqMode != "connect") {
        LogError("PortParamsLoader", "invalid zmq mode: {}", params.channel.zmqMode);
        return false;
    }
    *out = params;
    return true;
}

}  // namespace

bool PortParamsLoader::loadFromEnv(const std::string& portName, PortParams* out, char specSeparator) const
{
    // UBSIM_PORTS 由 manager 注入，格式为多个 spec 以指定分隔符分隔。
    const char* env = std::getenv("UBSIM_PORTS");
    if (env == nullptr) {
        LogError("PortParamsLoader", "UBSIM_PORTS not set");
        return false;
    }

    const std::string envValue(env);
    std::istringstream stream(envValue);
    std::string spec;
    while (std::getline(stream, spec, specSeparator)) {
        const std::string trimmed = Trim(spec);
        if (trimmed.empty()) {
            continue;
        }
        PortParams params;
        if (!ParsePortSpec(trimmed, &params)) {
            return false;
        }
        if (params.name == portName) {
            // 只返回当前 simulator 请求的端口配置。
            *out = params;
            return true;
        }
    }
    LogError("PortParamsLoader", "port not found: {}", portName);
    return false;
}

}  // namespace ubsim
