/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#ifndef UBSIM_MEMDEV_H_
#define UBSIM_MEMDEV_H_

#include <cstdint>
#include <string>

#include "ns3/callback.h"
#include "ns3/nstime.h"
#include "ns3/object.h"
#include "ns3/packet.h"
#include "ns3/type-id.h"
#include "ns3/event-id.h"
#include "ns3/simulator.h"

#include "adapter/port/memory_port.h"
#include "adapter/message/memory_message.h"
#include "adapter/utils/port_params_loader.h"
using namespace ubsim;

namespace ns3 {
namespace ubsim {

class UbsimMemDev : public Object {
public:
    UbsimMemDev();
    ~UbsimMemDev() override;

    bool init(const std::string& port_name);

    bool poll(uint64_t now_ts);

    // ----------- 发消息 -----------

    // 发起 READ_REQ
    bool SendReadReq(uint64_t req_id, uint16_t src, uint16_t dst, uint64_t addr, uint16_t len);

    // 发起 WRITE_REQ
    bool SendWriteReq(uint64_t req_id, uint16_t src, uint16_t dst, uint64_t addr, Ptr<Packet> data, bool posted = false);

    // 发送响应（target 用）
    bool SendReadResp(uint64_t req_id, uint16_t src, uint16_t dst, Ptr<Packet> data);
    bool SendWriteResp(uint64_t req_id, uint16_t src, uint16_t dst);

    // ----------- 回调设置 -----------

    // 请求到达
    // src, dst, req_id, addr, len
    using ReadReqCallback = Callback<void, uint16_t, uint16_t, uint64_t, uint64_t, uint16_t>;
    // src, dst, req_id, addr, data, posted
    using WriteReqCallback = Callback<void, uint16_t, uint16_t, uint64_t, uint64_t, Ptr<Packet>, bool>;

    // 响应到达
    // req_id, data
    using ReadRespCallback = Callback<void, uint64_t, Ptr<Packet>>;
    // req_id
    using WriteRespCallback = Callback<void, uint64_t>;

    void SetReadReqCallback(ReadReqCallback cb)
    {
        m_onReadReq = cb;
    }
    void SetWriteReqCallback(WriteReqCallback cb)
    {
        m_onWriteReq = cb;
    }
    void SetReadRespCallback(ReadRespCallback cb)
    {
        m_onReadResp = cb;
    }
    void SetWriteRespCallback(WriteRespCallback cb)
    {
        m_onWriteResp = cb;
    }

    void SetPollInterval(uint64_t interval)
    {
        pollInterval = interval;
    }

protected:
    uint64_t curTick() const
    {
        return Simulator::Now().ToInteger(Time::PS);
    }
    void processMsg(MemMessage* msg);

private:
    void processInput();
    void processOutput();
    void startProcess();

    /** UBSIM内存端口，用于消息通信 */
    MemPort ubsimPort;

    EventId inEvent;
    EventId outSyncEvent;

    uint64_t pollInterval;
    bool is_sync_enabled;
    bool is_terminated = false;

    ReadReqCallback m_onReadReq;
    WriteReqCallback m_onWriteReq;
    ReadRespCallback m_onReadResp;
    WriteRespCallback m_onWriteResp;

    void FillCommonReq_(MemMessage* m, uint64_t req_id, uint64_t addr, uint16_t len, MemMessageType type);
    static Ptr<Packet> PacketFromBytes_(const uint8_t* p, uint32_t len);
};

}  // namespace ubsim
}  // namespace ns3

#endif  // UBSIM_MEMDEV_H_