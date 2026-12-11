/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include <algorithm>
#include <exception>
#include <utility>

#include <adapter/channel/zmq_channel.h>
#include <adapter/logging/logger.h>

namespace ubsim {

ZmqChannel::ZmqChannel() = default;

ZmqChannel::~ZmqChannel()
{
    try {
        socket.close();
    } catch (const zmq::error_t& e) {
        LogError("ZmqChannel", "socket close failed: {}", e.what());
    } catch (const std::exception& e) {
        LogError("ZmqChannel", "socket close failed: {}", e.what());
    } catch (...) {
        LogError("ZmqChannel", "socket close failed: unknown exception");
    }

    try {
        context.shutdown();
        context.close();
    } catch (const zmq::error_t& e) {
        LogError("ZmqChannel", "context cleanup failed: {}", e.what());
    } catch (const std::exception& e) {
        LogError("ZmqChannel", "context cleanup failed: {}", e.what());
    } catch (...) {
        LogError("ZmqChannel", "context cleanup failed: unknown exception");
    }
}

bool ZmqChannel::init(const ChannelParams& params)
{
    // 保存通道参数并完成 endpoint 连接（bind/connect）。
    this->params = params;

    entrySize = this->params.entrySize;
    if (entrySize == 0) {
        return false;
    }

    try {
        if (this->params.zmqMode == "bind") {
            socket.bind(this->params.zmqEndpoint);
        } else if (this->params.zmqMode == "connect") {
            socket.connect(this->params.zmqEndpoint);
        } else {
            LogError("ZmqChannel", "invalid zmq mode: {}", this->params.zmqMode);
            return false;
        }
    } catch (const zmq::error_t& e) {
        LogError("ZmqChannel", "zmq endpoint failed: {} ({})", this->params.zmqEndpoint, e.what());
        return false;
    }

    return true;
}

void ZmqChannel::pumpRx()
{
    // 非阻塞拉取一条消息，避免 receive 卡住仿真主循环。
    zmq::message_t mPayload;
    zmq::recv_result_t r1;
    try {
        r1 = socket.recv(mPayload, zmq::recv_flags::dontwait);
    } catch (const zmq::error_t& e) {
        LogError("ZmqChannel", "recv failed: {}", e.what());
        return;
    }
    if (!r1.has_value()) {
        return;
    }

    RxItem item;
    // 固定按 entrySize 缓冲，保持端口层处理逻辑一致。
    item.buf.resize(entrySize, 0);

    const size_t copyLen = (mPayload.size() < entrySize) ? mPayload.size() : entrySize;
    std::copy_n(static_cast<const uint8_t*>(mPayload.data()), copyLen, item.buf.data());

    auto* base = reinterpret_cast<MessageHeader*>(item.buf.data());
    base->owner = MessageOwner::kConsumer;
    item.ts = base->timestamp;
    item.bytes = copyLen;

    rxQueue.push_back(std::move(item));
}

MessageHeader* ZmqChannel::receive(uint64_t timestamp)
{
    // 该通道不依赖调用方 timestamp，时间排序由上层 BasePort 负责。
    (void)timestamp;
    if (rxQueue.empty()) {
        pumpRx();
    }
    if (rxQueue.empty()) {
        currentRxBytes = 0;
        return nullptr;
    }
    currentRx = std::move(rxQueue.front().buf);
    currentRxBytes = rxQueue.front().bytes;
    rxQueue.pop_front();
    return reinterpret_cast<MessageHeader*>(currentRx.data());
}

size_t ZmqChannel::receiveBytes() const
{
    return currentRxBytes;
}

MessageHeader* ZmqChannel::allocate_send_buffer(uint64_t timestamp)
{
    // allocate_send_buffer 时记录“当前仿真时间”，此时语义为当前事件包的发生时间。
    auto* buf = new uint8_t[entrySize];
    std::fill_n(buf, entrySize, 0);

    auto* header = reinterpret_cast<MessageHeader*>(buf);
    header->timestamp = timestamp;
    return header;
}

bool ZmqChannel::send(MessageHeader* msg)
{
    if (msg == nullptr) {
        return false;
    }
    // 实际发送前再叠加链路时延，保持链路传播语义不变。
    msg->timestamp += params.linkLatency;
    try {
        msg->owner = MessageOwner::kConsumer;
        socket.send(zmq::buffer((const void*)msg, entrySize), zmq::send_flags::none);
    } catch (const zmq::error_t& e) {
        LogError("ZmqChannel", "send failed: {}", e.what());
        return false;
    }
    // ZMQ 发送成功后由通道负责释放 allocate_send_buffer 的缓冲区。
    delete[] reinterpret_cast<uint8_t*>(msg);
    return true;
}

size_t ZmqChannel::messageBytes() const
{
    return entrySize;
}

}  // namespace ubsim
