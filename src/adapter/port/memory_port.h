/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#ifndef UBSIM_MEMORY_PORT_H_
#define UBSIM_MEMORY_PORT_H_

#include <cstddef>
#include <cstdint>
#include <memory>

#include <adapter/channel/channel_iface.h>
#include <adapter/message/memory_message.h>
#include <adapter/port/base_port.h>

namespace ubsim {

/**
 * @brief 面向内存协议的端口包装器。
 *
 * @details
 * MemPort 在 BasePort 之上提供类型安全的内存消息接口（MemMessage），
 * 使上层组件无需直接处理通用 MessageHeader 转换，减少误用风险。
 */
class MemPort {
public:
    /** @brief 使用默认通道工厂初始化内存端口。 */
    bool init(const PortParams& params);
    /** @brief 使用外部注入通道初始化，便于测试替身或不同传输实现。 */
    bool init(const PortParams& params, std::unique_ptr<Channel> channel);

    /** @brief 分配一条内存消息并写入时间戳。 */
    MemMessage* allocate_send_buffer(uint64_t timestamp);
    /** @brief 发送内存消息。 */
    bool send(MemMessage* msg);
    /** @brief 发送结束消息。 */
    bool terminate();
    /** @brief 返回底层通道支持的最大消息字节数。 */
    size_t maxMessageBytes() const;

    /** @brief 接收一条内存消息并返回接收状态。 */
    MemMessage* receive(uint64_t timestamp, ReceiveStatus* status);
    /** @brief 尝试发出同步消息以推进时间边界。 */
    bool emitSync(uint64_t timestamp);
    /** @brief 计算当前时刻可安全发送的时间戳。 */
    uint64_t safeTimestamp(uint64_t currentTs) const;

private:
    BasePort basePort;
};

}  // namespace ubsim

#endif  // UBSIM_MEMORY_PORT_H_
