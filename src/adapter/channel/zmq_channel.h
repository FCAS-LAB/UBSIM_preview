/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */
#ifndef UBSIM_CHANNEL_ZMQ_CHANNEL_H_
#define UBSIM_CHANNEL_ZMQ_CHANNEL_H_

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>
#include <zmq.hpp>

#include <adapter/channel/channel_iface.h>
#include <adapter/message/message_header.h>
#include <adapter/port/base_port.h>

namespace ubsim {

/**
 * @brief 基于 ZeroMQ PAIR socket 的通道实现。
 *
 * @details
 * 该类负责：
 * - 按配置完成 bind/connect；
 * - 将 socket 收到的帧缓存为本地队列并按时间戳可见性出队；
 * - 提供与 Channel 接口兼容的发送缓冲分配与发送能力。
 */
class ZmqChannel final : public Channel {
public:
    explicit ZmqChannel();
    ~ZmqChannel() override;

    /** @brief 初始化 ZMQ socket，并按参数执行 bind/connect。 */
    bool init(const ChannelParams& params) override;

    /** @brief 从内部接收队列弹出一条当前时刻可见消息。 */
    MessageHeader* receive(uint64_t timestamp) override;
    /** @brief 返回上一条接收消息的字节数。 */
    size_t receiveBytes() const override;
    /** @brief 分配发送缓冲区并填充基础头部。 */
    MessageHeader* allocate_send_buffer(uint64_t timestamp) override;
    /** @brief 发送一条消息到对端。 */
    bool send(MessageHeader* msg) override;
    /** @brief 返回配置的 entrySize（单消息容量上限）。 */
    size_t messageBytes() const override;

private:
    /** @brief 收包后暂存在本地队列的条目。 */
    struct RxItem {
        uint64_t ts;  ///< 消息时间戳
        size_t bytes;  ///< 有效负载字节数
        std::vector<uint8_t> buf;
    };

    /** @brief 尽可能从 socket 拉取消息并写入 rxQueue。 */
    void pumpRx();

    ChannelParams params{};
    size_t entrySize = 0;

    zmq::context_t context{1};
    zmq::socket_t socket{context, zmq::socket_type::pair};

    mutable std::deque<RxItem> rxQueue;
    std::vector<uint8_t> currentRx;
    size_t currentRxBytes = 0;
};

}  // namespace ubsim

#endif  // UBSIM_CHANNEL_ZMQ_CHANNEL_H_
