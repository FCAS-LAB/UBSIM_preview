/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <utility>

#include <adapter/port/base_port.h>
#include <adapter/message/message_header.h>
#include <adapter/logging/logger.h>
#include <adapter/message/memory_message_names.h>

namespace ubsim {

BasePort::BasePort() = default;

bool BasePort::init(const PortParams& params, std::unique_ptr<Channel> channelPtr)
{
    // required 模式下，链路时延不能小于同步间隔，否则时间推进不成立。
    if (params.channel.syncMode == SyncMode::kRequired && params.channel.linkLatency < params.channel.syncInterval) {
        LogError("BasePort", "latency must be larger or equal to sync interval");
        return false;
    }
    if (!channelPtr) {
        return false;
    }
    this->params = params;
    channel = std::move(channelPtr);
    timeSync.configure(this->params.channel);
    return this->channel->init(this->params.channel);
}

namespace {

void SetStatus(ReceiveStatus* status, ReceiveStatus value)
{
    if (status != nullptr) {
        *status = value;
    }
}

}  // namespace

MessageHeader* BasePort::receive(uint64_t timestamp, ReceiveStatus* status)
{
    // 优先处理缓存的 future 消息，保证消息按仿真时间顺序可见。
    if (pendingValid) {
        if (pendingTimestamp <= timestamp) {
            lastRxTimestamp = pendingTimestamp;
            SetStatus(status, ReceiveStatus::kMessage);
            auto* pendingMsg = reinterpret_cast<MessageHeader*>(pendingRx.data());
            clearPendingState();
            return pendingMsg;
        }
        SetStatus(status, ReceiveStatus::kPendingFuture);
        return nullptr;
    }

    // 没有 pending 时再从底层通道拉取。
    auto* msg = channel->receive(timestamp);
    if (msg == nullptr) {
        SetStatus(status, ReceiveStatus::kEmpty);
        return nullptr;
    }

    const size_t receivedBytes = channel->receiveBytes();
    const size_t messageBytes = maxMessageBytes();
    if (receivedBytes < sizeof(MessageHeader) || receivedBytes > messageBytes) {
        LogError("BasePort", "invalid received size: {} (expected: {}..{})", receivedBytes, sizeof(MessageHeader),
                 messageBytes);
        SetStatus(status, ReceiveStatus::kEmpty);
        return nullptr;
    }

    LogDebug("BasePort", "received msg ts={} now={} protocol={}({}) type={}({}) control={}({})", msg->timestamp,
             timestamp, ToString(msg->protocolId), ToUnderlying(msg->protocolId),
             MessageTypeName(msg->protocolId, msg->messageType), msg->messageType, ToString(msg->control),
             ToUnderlying(msg->control));

    const uint64_t msgTimestamp = msg->timestamp;
    lastRxTimestamp = msgTimestamp;
    const bool requireSync = (params.channel.syncMode == SyncMode::kRequired);
    if (requireSync && msgTimestamp > timestamp) {
        // 仅在 required 模式暂存 future 消息，确保跨进程时间边界一致。
        pendingRx.assign(messageBytes, 0);
        std::copy_n(reinterpret_cast<const uint8_t*>(msg), receivedBytes, pendingRx.data());
        pendingValid = true;
        pendingTimestamp = msgTimestamp;
        pendingBytes = receivedBytes;
        SetStatus(status, ReceiveStatus::kPendingFuture);
        return nullptr;
    }

    SetStatus(status, ReceiveStatus::kMessage);
    return msg;
}

void BasePort::clearPendingState()
{
    pendingValid = false;
    pendingTimestamp = 0;
    pendingBytes = 0;
}

bool BasePort::send(MessageHeader* msg)
{
    if (msg == nullptr) {
        return false;
    }
    // 统一打印关键字段，便于链路问题排查。
    LogDebug("BasePort", "sending msg ts={} protocol={}({}) type={}({}) control={}({})", msg->timestamp,
             ToString(msg->protocolId), ToUnderlying(msg->protocolId),
             MessageTypeName(msg->protocolId, msg->messageType), msg->messageType, ToString(msg->control),
             ToUnderlying(msg->control));
    return channel->send(msg);
}

MessageHeader* BasePort::allocate_send_buffer(uint64_t timestamp)
{
    return channel->allocate_send_buffer(timestamp);
}

bool BasePort::terminate()
{
    auto* msg = allocate_send_buffer(0);
    if (!msg) {
        LogWarn("BasePort", "Failed to allocate terminate message.");
        return false;
    }
    msg->protocolId = ProtocolId::kBase;
    msg->control = MessageControl::kTerminate;
    return send(msg);
}

uint64_t BasePort::receiveTimestamp() const
{
    // 若存在 future 消息，返回其时间戳作为当前可观察上界。
    if (pendingValid) {
        return pendingTimestamp;
    }
    return lastRxTimestamp;
}

size_t BasePort::maxMessageBytes() const
{
    return channel->messageBytes();
}

bool BasePort::emitSync(uint64_t timestamp)
{
    return timeSync.emitSync(this, timestamp);
}

uint64_t BasePort::safeTimestamp(uint64_t currentTs) const
{
    return timeSync.safeTimestamp(*this, currentTs);
}

}  // namespace ubsim
