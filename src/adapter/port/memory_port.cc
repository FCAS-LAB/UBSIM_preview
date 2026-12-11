/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include "adapter/port/memory_port.h"

#include <utility>

#include <adapter/channel/zmq_channel.h>

namespace ubsim {

bool MemPort::init(const PortParams& params)
{
    std::unique_ptr<Channel> channel = std::make_unique<ZmqChannel>();
    return init(params, std::move(channel));
}

bool MemPort::init(const PortParams& params, std::unique_ptr<Channel> channel)
{
    if (!basePort.init(params, std::move(channel))) {
        return false;
    }
    return true;
}

MemMessage* MemPort::allocate_send_buffer(uint64_t timestamp)
{
    return reinterpret_cast<MemMessage*>(basePort.allocate_send_buffer(timestamp));
}

bool MemPort::send(MemMessage* msg)
{
    if (msg == nullptr) {
        return false;
    }
    msg->header.protocolId = ProtocolId::kMemory;
    msg->setControl(MessageControl::kPayload);
    return basePort.send(&msg->header);
}

bool MemPort::terminate()
{
    return basePort.terminate();
}

size_t MemPort::maxMessageBytes() const
{
    return basePort.maxMessageBytes();
}

MemMessage* MemPort::receive(uint64_t timestamp, ReceiveStatus* status)
{
    return reinterpret_cast<MemMessage*>(basePort.receive(timestamp, status));
}

bool MemPort::emitSync(uint64_t timestamp)
{
    return basePort.emitSync(timestamp);
}

uint64_t MemPort::safeTimestamp(uint64_t currentTs) const
{
    return basePort.safeTimestamp(currentTs);
}

}  // namespace ubsim
