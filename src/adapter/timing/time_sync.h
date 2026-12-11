/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#ifndef UBSIM_TIMING_TIME_SYNC_H_
#define UBSIM_TIMING_TIME_SYNC_H_

#include <cstdint>

namespace ubsim {

class BasePort;
struct ChannelParams;

/**
 * @brief 跨进程时间同步辅助器。
 *
 * @details
 * TimeSync 按通道策略决定何时发送 SYNC 控制消息，并基于最近接收时间戳
 * 计算“安全发送时间”，防止本地时间推进超过对端可见窗口。
 */
class TimeSync {
public:
    /** @brief 从通道参数初始化同步策略。 */
    void configure(const ChannelParams& params);

    /** @brief 计算当前可安全发送的时间戳。 */
    uint64_t safeTimestamp(const BasePort& basePort, uint64_t currentTs) const;
    /** @brief 按同步周期发送 SYNC 控制消息。 */
    bool emitSync(BasePort* basePort, uint64_t timestamp);

private:
    bool enabled = false;
    uint64_t syncInterval = 0;
    uint64_t lastSyncTs = 0;
};

}  // namespace ubsim

#endif  // UBSIM_TIMING_TIME_SYNC_H_
