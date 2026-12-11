/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */
#ifndef UBSIM_CHANNEL_IFACE_H_
#define UBSIM_CHANNEL_IFACE_H_

#include <cstddef>
#include <cstdint>

#include <adapter/message/message_header.h>

namespace ubsim {

struct ChannelParams;

/**
 * @brief 通道抽象接口，定义 UBSIM 统一的消息收发生命周期。
 *
 * @details
 * 所有传输实现（例如 ZMQ、共享内存等）都需要实现该接口，以保证上层端口代码
 * 只依赖统一语义：初始化、按时间戳收取消息、分配发送缓冲并发送。
 *
 * @note receive()/allocate_send_buffer() 返回的是通道拥有的缓冲区视图，调用方不应跨生命周期持有。
 */
class Channel {
public:
    virtual ~Channel() = default;

    /** @brief 使用通道参数完成底层资源初始化。 */
    virtual bool init(const ChannelParams& params) = 0;

    /** @brief 按给定时间戳尝试接收一条消息；无消息时返回 nullptr。 */
    virtual MessageHeader* receive(uint64_t timestamp) = 0;
    /** @brief 返回最近一次非空 receive() 结果的字节数。 */
    virtual size_t receiveBytes() const = 0;

    /** @brief 分配一块由通道管理的发送缓冲区，并写入时间戳。 */
    virtual MessageHeader* allocate_send_buffer(uint64_t timestamp) = 0;
    /** @brief 发送 allocate_send_buffer() 返回的消息缓冲区。 */
    virtual bool send(MessageHeader* msg) = 0;

    /** @brief 返回单条消息允许的最大字节数（含头部）。 */
    virtual size_t messageBytes() const = 0;
};

}  // namespace ubsim

#endif  // UBSIM_CHANNEL_IFACE_H_
