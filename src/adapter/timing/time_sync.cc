/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include "adapter/timing/time_sync.h"

#include <algorithm>

#include <adapter/port/base_port.h>
#include <adapter/message/message_header.h>

namespace ubsim {

void TimeSync::configure(const ChannelParams& params)
{
    // 仅 required 模式启用强同步；disabled 模式不注入同步消息。
    enabled = (params.syncMode == SyncMode::kRequired);
    syncInterval = params.syncInterval;
    lastSyncTs = 0;
}

uint64_t TimeSync::safeTimestamp(const BasePort& basePort, uint64_t currentTs) const
{
    // 以接收侧时间戳为上限，防止本地时间推进过快。
    const uint64_t receivedTs = basePort.receiveTimestamp();
    if (!enabled || syncInterval == 0) {
        return receivedTs;
    }
    // 首次同步基于当前时间，后续同步按固定间隔推进。
    const uint64_t nextSync = (lastSyncTs == 0) ? (currentTs + syncInterval) : (lastSyncTs + syncInterval);
    return std::min(receivedTs, nextSync);
}

bool TimeSync::emitSync(BasePort* basePort, uint64_t timestamp)
{
    // 未启用同步时直接返回，避免引入额外控制流量。
    if (!enabled) {
        return true;
    }

    // 若距离上次同步未到周期，跳过发送。
    if (lastSyncTs > 0 && timestamp - lastSyncTs < syncInterval) {
        return true;
    }

    MessageHeader* msg = basePort->allocate_send_buffer(timestamp);
    if (msg == nullptr) {
        return false;
    }

    // 构造基础协议下的 SYNC 控制消息。
    msg->protocolId = ProtocolId::kBase;
    msg->messageType = 0;
    msg->control = MessageControl::kSync;
    if (!basePort->send(msg)) {
        return false;
    }
    lastSyncTs = timestamp;
    return true;
}

}  // namespace ubsim
