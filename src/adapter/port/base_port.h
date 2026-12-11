/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#ifndef UBSIM_PORT_BASE_PORT_H_
#define UBSIM_PORT_BASE_PORT_H_

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <adapter/channel/channel_iface.h>
#include <adapter/message/message_header.h>
#include <adapter/timing/time_sync.h>

namespace ubsim {

/**
 * @brief 端口级同步策略。
 *
 * @details
 * - kDisabled: 不发送/处理同步消息，按本地时间直接推进。
 * - kRequired: 按 syncInterval 周期发送 SYNC，约束跨进程时间窗口。
 */
enum class SyncMode {
    kDisabled,
    kRequired,
};

/**
 * @brief 通道公共参数，来源于 UBSIM_PORTS。
 */
struct ChannelParams {
    size_t entrySize = 1024;  ///< 单个消息槽字节上限（含 MessageHeader）
    size_t queueEntries = 1024;  ///< 队列槽位数量
    uint64_t linkLatency = 100 * 1000;  ///< 链路延迟（ps）
    uint64_t syncInterval = 100 * 1000;  ///< 同步周期（ps）
    SyncMode syncMode = SyncMode::kRequired;  ///< 是否启用时间同步

    std::string zmqEndpoint;  ///< ZMQ endpoint
    std::string zmqMode;  ///< ZMQ 模式：bind/connect
};

/** @brief 端口初始化参数。 */
struct PortParams {
    std::string name;
    ChannelParams channel{};
};

class MemPort;

/**
 * @brief 端口接收结果状态码。
 *
 * @details
 * - kMessage: 本次成功返回一条可消费消息。
 * - kEmpty: 当前无消息可读。
 * - kPendingFuture: 收到未来时间戳消息并暂存，需等待时间推进后再消费。
 */
enum class ReceiveStatus {
    kMessage,
    kEmpty,
    kPendingFuture,
};

/**
 * @brief 端口基础实现，封装通道收发与时间同步控制。
 *
 * @details
 * BasePort 是适配层端口逻辑核心，负责：
 * - 持有并驱动具体 Channel；
 * - 维护接收时间戳与 future-message 暂存状态；
 * - 协同 TimeSync 进行安全时间戳计算与同步消息发射。
 */
class BasePort {
public:
    BasePort();

    /** @brief 绑定端口参数与通道实例并完成初始化。 */
    bool init(const PortParams& params, std::unique_ptr<Channel> channel);
    /** @brief 尝试在 timestamp 时刻拉取一条消息，并返回接收状态。 */
    MessageHeader* receive(uint64_t timestamp, ReceiveStatus* status);
    /** @brief 发送一条由 allocate_send_buffer() 或上层包装器构造的消息。 */
    bool send(MessageHeader* msg);
    /** @brief 发送一条结束消息消息。 */
    bool terminate();

private:
    friend class MemPort;
    friend class TimeSync;

    /** @brief 申请发送缓冲区并写入基础头部。 */
    MessageHeader* allocate_send_buffer(uint64_t timestamp);
    /** @brief 返回最近一次成功接收的数据时间戳。 */
    uint64_t receiveTimestamp() const;
    /** @brief 返回通道允许的最大消息大小。 */
    size_t maxMessageBytes() const;
    /** @brief 触发一次同步消息发送（由 TimeSync 决定是否真正发送）。 */
    bool emitSync(uint64_t timestamp);
    /** @brief 计算当前可安全发送的时间戳，避免超过同步窗口。 */
    uint64_t safeTimestamp(uint64_t currentTs) const;
    /** @brief 清除 future-message 暂存状态。 */
    void clearPendingState();

    std::unique_ptr<Channel> channel;
    PortParams params{};
    uint64_t lastRxTimestamp = 0;
    std::vector<uint8_t> pendingRx{};
    bool pendingValid = false;
    uint64_t pendingTimestamp = 0;
    size_t pendingBytes = 0;
    TimeSync timeSync{};
};

}  // namespace ubsim

#endif  // UBSIM_PORT_BASE_PORT_H_
