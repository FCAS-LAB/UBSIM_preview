/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#ifndef UBSIM_SIMS_COMMON_MEM_COMMON_H_
#define UBSIM_SIMS_COMMON_MEM_COMMON_H_

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <stdexcept>
#include <sstream>
#include <string>
#include <vector>

#include <adapter/logging/logger.h>
#include <adapter/message/memory_message_types.hpp>

namespace ubsim::common {

/** @brief 示例内存流量请求描述。 */
struct MemRequest {
    ubsim::MemMessageType type = ubsim::kMemReadReq;
    uint64_t reqId = 0;
    uint64_t addr = 0;
    uint32_t len = 0;
    std::vector<uint8_t> data;
    uint64_t launchTimestamp = 0;
};

/** @brief 去除字符串首尾空白字符。 */
inline std::string Trim(const std::string& text)
{
    const auto begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) {
        return "";
    }
    const auto end = text.find_last_not_of(" \t\r\n");
    return text.substr(begin, end - begin + 1);
}

/** @brief 按逗号切分 CSV 行并去除字段首尾空白。 */
inline std::vector<std::string> SplitCsvLine(const std::string& line)
{
    std::vector<std::string> fields;
    std::stringstream ss(line);
    std::string field;
    while (std::getline(ss, field, ',')) {
        fields.push_back(Trim(field));
    }
    return fields;
}

/** @brief 解析 uint64，支持十进制与 0x 前缀十六进制。 */
inline bool ParseUint64(const std::string& text, uint64_t* out)
{
    const std::string trimmed = Trim(text);
    if (trimmed.empty()) {
        return false;
    }

    size_t parsedLen = 0;
    try {
        const unsigned long long value = std::stoull(trimmed, &parsedLen, 0);
        if (parsedLen != trimmed.size() || value > std::numeric_limits<uint64_t>::max()) {
            return false;
        }
        *out = static_cast<uint64_t>(value);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

/** @brief 将操作类型字符串解析为消息类型。 */
inline bool ParseOpType(const std::string& text, ubsim::MemMessageType* type)
{
    std::string normalized;
    normalized.reserve(text.size());
    std::transform(text.begin(), text.end(), std::back_inserter(normalized),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    if (normalized == "r" || normalized == "read" || normalized == "readreq") {
        *type = ubsim::kMemReadReq;
        return true;
    }
    if (normalized == "w" || normalized == "write" || normalized == "writereq") {
        *type = ubsim::kMemWriteReq;
        return true;
    }
    return false;
}

/** @brief 解析并校验请求长度字段。 */
inline bool ParseLength(const std::string& text, uint32_t* len)
{
    uint64_t value = 0;
    if (!ParseUint64(text, &value) || value == 0 || value > UINT32_MAX) {
        ubsim::LogError("common", "invalid len: {}", text);
        return false;
    }
    *len = static_cast<uint32_t>(value);
    return true;
}

/** @brief 解析十六进制 payload 文本并校验长度。 */
inline bool ParseHexPayload(const std::string& text, uint32_t expectedLen, std::vector<uint8_t>* out)
{
    std::string hex;
    hex.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (std::isspace(static_cast<unsigned char>(c)) || c == ':' || c == '-' || c == '_') {
            continue;
        }
        if (c == '0' && i + 1 < text.size() && (text[i + 1] == 'x' || text[i + 1] == 'X')) {
            ++i;
            continue;
        }
        if (!std::isxdigit(static_cast<unsigned char>(c))) {
            ubsim::LogError("common", "payload contains non-hex character");
            return false;
        }
        hex.push_back(c);
    }

    if ((hex.size() % 2U) != 0U) {
        ubsim::LogError("common", "payload hex digit count must be even");
        return false;
    }

    out->clear();
    out->reserve(hex.size() / 2);
    for (size_t i = 0; i < hex.size(); i += 2) {
        unsigned long value = 0;
        try {
            value = std::stoul(hex.substr(i, 2), nullptr, 16);
        } catch (const std::exception&) {
            ubsim::LogError("common", "payload contains invalid byte");
            return false;
        }
        if (value > 0xffUL) {
            ubsim::LogError("common", "payload contains invalid byte");
            return false;
        }
        out->push_back(static_cast<uint8_t>(value));
    }

    if (out->size() != expectedLen) {
        ubsim::LogError("common", "payload length mismatch, expected {} bytes, got {}", expectedLen, out->size());
        return false;
    }
    return true;
}

/** @brief 为写请求解析 payload；缺省时填充全 0。 */
inline bool ParseWritePayload(const std::vector<std::string>& fields, MemRequest* req)
{
    if (fields.size() < 5 || fields[4].empty()) {
        req->data.assign(req->len, 0);
        return true;
    }
    return ParseHexPayload(fields[4], req->len, &req->data);
}

/** @brief 解析一行 trace 文本为请求对象。 */
inline bool ParseTraceLine(const std::string& line, uint32_t lineNo, uint64_t reqId, MemRequest* req, bool* shouldSkip)
{
    const std::string trimmed = Trim(line);
    if (trimmed.empty() || trimmed[0] == '#') {
        *shouldSkip = true;
        return true;
    }

    const std::vector<std::string> fields = SplitCsvLine(trimmed);
    if (fields.size() < 4) {
        ubsim::LogError("common", "line {} requires at least 4 fields", lineNo);
        return false;
    }
    if (fields[0] == "timestamp_ps") {
        *shouldSkip = true;
        return true;
    }

    if (!ParseUint64(fields[0], &req->launchTimestamp)) {
        ubsim::LogError("common", "line {} has invalid timestamp", lineNo);
        return false;
    }
    if (!ParseOpType(fields[1], &req->type)) {
        ubsim::LogError("common", "line {} has invalid op type", lineNo);
        return false;
    }
    if (!ParseUint64(fields[2], &req->addr)) {
        ubsim::LogError("common", "line {} has invalid addr", lineNo);
        return false;
    }
    if (!ParseLength(fields[3], &req->len)) {
        ubsim::LogError("common", "line {} has invalid len", lineNo);
        return false;
    }

    req->reqId = reqId;
    if (req->type == ubsim::kMemWriteReq && !ParseWritePayload(fields, req)) {
        ubsim::LogError("common", "line {} has invalid write payload", lineNo);
        return false;
    }
    return true;
}

/** @brief 使用 seed 相关模式填充请求 payload。 */
inline void FillPattern(std::vector<uint8_t>* payload, uint64_t seed)
{
    for (size_t i = 0; i < payload->size(); ++i) {
        (*payload)[i] = static_cast<uint8_t>((seed + i) & 0xff);
    }
}

/** @brief 将二进制数据转换为十六进制摘要字符串。 */
inline std::string HexSnippet(const uint8_t* data, size_t len, size_t maxLen = 32)
{
    std::ostringstream out;
    const size_t count = std::min(len, maxLen);
    out << std::hex << std::setfill('0');
    for (size_t i = 0; i < count; ++i) {
        out << std::setw(2) << static_cast<int>(data[i]);
        if (i + 1 < count) {
            out << " ";
        }
    }
    if (len > maxLen) {
        out << " ...";
    }
    return out.str();
}

}  // namespace ubsim::common

#endif  // UBSIM_SIMS_COMMON_MEM_COMMON_H_
