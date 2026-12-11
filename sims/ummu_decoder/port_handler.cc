/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include "port_handler.h"
#include "ummu_decoder.h"

#include <stdexcept>

namespace ubsim {

// ========== PortHandler 实现 ==========

PortHandler::PortHandler(UmmuDecoder *owner, const std::string &port_name)
    : owner_(owner),
      port_name_(port_name),
      initialized_(false)
{
    // 空指针校验，防止后续使用owner_时出现空指针解引用
    if (!owner) {
        throw std::invalid_argument("owner cannot be null");
    }
}

bool PortHandler::init()
{
    PortParams params;
    PortParamsLoader loader;

    if (loader.loadFromEnv(port_name_, &params)) {
        if (port_.init(params)) {
            ubsim::LogInfo("PortHandler", "Connected to port: {}", port_name_);
            initialized_ = true;
            return true;
        } else {
            ubsim::LogWarn("PortHandler", "Failed to init port: {}", port_name_);
        }
    } else {
        ubsim::LogDebug("PortHandler", "Port not configured: {} (ignore)", port_name_);
    }

    return false;
}

void PortHandler::poll(uint64_t timestamp)
{
    if (!initialized_) {
        return;
    }

    port_.emitSync(timestamp);
    ReceiveStatus status;

    while (true) {
        MemMessage *msg = port_.receive(timestamp, &status);
        if (msg == nullptr || status == ubsim::ReceiveStatus::kEmpty ||
            status == ubsim::ReceiveStatus::kPendingFuture) {
            // 当前管道已空，跳出内部收包循环
            break;
        }
        if (msg->isSync()) {
            // 忽略纯Sync消息
            continue;
        }

        // 收到结束消息，关闭当前通道
        if (msg->isTerminate()) {
            initialized_ = false;
            ubsim::LogInfo("PortHandler", "Node {}: receive terminate message, shutdown current port", owner_->nodeId());
            return;
        }

        // 打印接收到的消息时间戳信息
        uint64_t ummu_ts = owner_ ? owner_->currentTimestamp() : 0;
        ubsim::LogInfo("PortHandler", "[RECV] port={} ummu_ts={} msg_ts={} type={} requestId={}", port_name_, ummu_ts,
                       msg->header.timestamp, static_cast<uint16_t>(msg->getType()), msg->requestId);

        handleMessage(msg);
    }
}

bool PortHandler::send(MemMessage *msg)
{
    if (!initialized_) {
        ubsim::LogWarn("PortHandler", "Cannot send: port not initialized");
        return false;
    }

    return port_.send(msg);
}

// ========== Gem5PortHandler 实现 ==========

void Gem5PortHandler::handleMessage(MemMessage *msg)
{
    if (!msg || !owner_) {
        return;
    }

    // 默认Gem5发过来的报文中的src和dst是未初始化的
    // 由于gem5与ummu绑定，因此的src采用ummu指定的node_id
    // dst默认为本地，后续会根据访问地址被修改
    msg->sourceId = owner_->nodeId();
    msg->targetId = owner_->nodeId();

    // 将消息转发给UmmuDecoder处理
    switch (msg->getType()) {
        case MemMessageType::kReadReq:
        case MemMessageType::kWriteReq:
            owner_->handleGem5ReadWriteRequest(msg);
            break;
        case MemMessageType::kMallocReq:
        case MemMessageType::kFreeReq:
            owner_->handleGem5MallocFreeRequest(msg);
            break;
        default:
            ubsim::LogWarn("Gem5PortHandler", "Unknown message type: {}", static_cast<uint16_t>(msg->getType()));
            break;
    }
}

// ========== GAPortHandler 实现 ==========

void GAPortHandler::handleMessage(MemMessage *msg)
{
    if (!msg || !owner_) {
        return;
    }

    // 处理来自GA的消息
    switch (msg->getType()) {
        case MemMessageType::kReadResp:
        case MemMessageType::kWriteResp:
            // 地址翻译响应
            owner_->handleGAResponse(msg);
            break;
        case MemMessageType::kMallocResp:
            // malloc响应
            owner_->handleGAMallocResponse(msg);
            break;
        case MemMessageType::kFreeResp:
            // free响应，只更新地址表项
            owner_->handleGAFreeResponse(msg);
            break;
        case MemMessageType::kErrorResp:
            ubsim::LogWarn("GAPortHandler", "GA returned error.");
            break;
        default:
            ubsim::LogWarn("GAPortHandler", "Unknown message type: {}", static_cast<uint16_t>(msg->getType()));
            break;
    }
}

// ========== RamulatorPortHandler 实现 ==========

void RamulatorPortHandler::handleMessage(MemMessage *msg)
{
    if (!msg || !owner_) {
        return;
    }

    // 处理本地内存响应
    switch (msg->getType()) {
        case MemMessageType::kReadResp:
            owner_->handleRamulatorReadResponse(msg);
            break;
        case MemMessageType::kWriteResp:
            owner_->handleRamulatorWriteResponse(msg);
            break;
        default:
            ubsim::LogWarn("RamulatorPortHandler", "Unknown message type: {}", static_cast<uint16_t>(msg->getType()));
            break;
    }
}

// ========== Ns3UbPortHandler 实现 ==========

void Ns3UbPortHandler::handleMessage(MemMessage *msg)
{
    if (!msg || !owner_) {
        return;
    }

    // 处理远端内存访问响应，或远端节点发来的请求
    switch (msg->getType()) {
        case MemMessageType::kReadResp:
            owner_->handleNS3ReadResponse(msg);
            break;
        case MemMessageType::kWriteResp:
            owner_->handleNS3WriteResponse(msg);
            break;
        case MemMessageType::kReadReq:
            // 远端节点发来的读请求
            owner_->handleRemoteReadRequest(msg);
            break;
        case MemMessageType::kWriteReq:
            // 远端节点发来的写请求
            owner_->handleRemoteWriteRequest(msg);
            break;
        default:
            ubsim::LogWarn("Ns3UbPortHandler", "Unknown message type: {}", static_cast<uint16_t>(msg->getType()));
            break;
    }
}

}  // namespace ubsim