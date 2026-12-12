/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include "ubsim-memdev.h"
#include "ubsim-network-control.h"
#include "ns3/log.h"
#include "ns3/string.h"
#include "ns3/integer.h"
#include "ns3/boolean.h"
#include "ns3/simulator.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace ns3 {
namespace ubsim {

NS_LOG_COMPONENT_DEFINE("UbsimMemDev");

namespace {
constexpr uint32_t kProcessInputPollBudget = 4096;
}

UbsimMemDev::UbsimMemDev() : pollInterval(0), is_sync_enabled(true)
{
    NS_LOG_FUNCTION(this);
    UbsimNetworkControlBridge::Get().RegisterMemDev(this);
}

UbsimMemDev::~UbsimMemDev()
{
    NS_LOG_FUNCTION(this);
    UbsimNetworkControlBridge::Get().UnregisterMemDev(this);
}

bool UbsimMemDev::init(const std::string& port_name)
{
    PortParams params_;
    PortParamsLoader loader_;

    if (!loader_.loadFromEnv(port_name, &params_)) {
        NS_LOG_ERROR("failed to load port params for " + port_name);
        return false;
    }

    if (!ubsimPort.init(params_)) {
        NS_LOG_ERROR("UBSIM MemPort init failed:    " + port_name);
    }
    if (params_.channel.syncMode == SyncMode::kRequired) {
        is_sync_enabled = true;
    } else {
        is_sync_enabled = false;
    }
    if (pollInterval == 0) {
        // 如果没有设置过此参数，默认使用环境变量中的 syncInterval 值
        pollInterval = params_.channel.syncInterval;
    }
    Simulator::ScheduleNow(&UbsimMemDev::startProcess, this);
    return true;
}

void UbsimMemDev::FillCommonReq_(MemMessage* m, uint64_t req_id, uint64_t addr, uint16_t len, MemMessageType type)
{
    m->requestId = req_id;
    m->address = addr;
    m->lengthBytes = len;
    m->setType(type);
}

Ptr<Packet> UbsimMemDev::PacketFromBytes_(const uint8_t* p, uint32_t len)
{
    if (len == 0) {
        return Create<Packet>();
    }
    return Create<Packet>(p, len);
}

bool UbsimMemDev::SendReadReq(uint64_t req_id, uint16_t src, uint16_t dst, uint64_t addr, uint16_t len)
{
    uint64_t currentTs = curTick();
    MemMessage* msg = ubsimPort.allocate_send_buffer(currentTs);
    if (!msg) {
        return false;
    }

    msg->sourceId = src;
    msg->targetId = dst;

    FillCommonReq_(msg, req_id, addr, len, MemMessageType::kReadReq);
    return ubsimPort.send(msg);
}

bool UbsimMemDev::SendWriteReq(uint64_t req_id, uint16_t src, uint16_t dst, uint64_t addr, Ptr<Packet> data, bool posted)
{
    if (!data)
        data = Create<Packet>();

    uint32_t len = data->GetSize();
    if (len > 0xffff) {
        NS_ABORT_MSG("WRITE len exceeds uint16_t");
    }

    uint64_t currentTs = curTick();
    MemMessage* msg = ubsimPort.allocate_send_buffer(currentTs);
    if (!msg) {
        return false;
    }

    msg->sourceId = src;
    msg->targetId = dst;

    FillCommonReq_(msg, req_id, addr, static_cast<uint16_t>(len),
                   posted ? MemMessageType::kWritePosted : MemMessageType::kWriteReq);
    data->CopyData((uint8_t*)msg->payload, len);

    return ubsimPort.send(msg);
}

bool UbsimMemDev::SendReadResp(uint64_t req_id, uint16_t src, uint16_t dst, Ptr<Packet> data)
{
    if (!data)
        data = Create<Packet>();

    uint32_t len = data->GetSize();
    if (len > 0xffff) {
        NS_ABORT_MSG("READ_RESP len exceeds uint16_t");
    }

    uint64_t currentTs = curTick();
    MemMessage* msg = ubsimPort.allocate_send_buffer(currentTs);
    if (!msg) {
        return false;
    }

    msg->sourceId = src;
    msg->targetId = dst;
    msg->requestId = req_id;
    msg->lengthBytes = static_cast<uint16_t>(len);
    msg->setType(MemMessageType::kReadResp);
    data->CopyData((uint8_t*)msg->payload, len);

    bool sent = ubsimPort.send(msg);
    if (sent) {
        UbsimNetworkControlBridge::Get().RecordDelivery(src, dst);
    }
    return sent;
}

bool UbsimMemDev::SendWriteResp(uint64_t req_id, uint16_t src, uint16_t dst)
{
    uint64_t currentTs = curTick();
    MemMessage* msg = ubsimPort.allocate_send_buffer(currentTs);
    if (!msg) {
        return false;
    }

    msg->sourceId = src;
    msg->targetId = dst;
    msg->requestId = req_id;
    msg->setType(MemMessageType::kWriteResp);
    bool sent = ubsimPort.send(msg);
    if (sent) {
        UbsimNetworkControlBridge::Get().RecordDelivery(src, dst);
    }
    return sent;
}

void UbsimMemDev::processMsg(MemMessage* msg)
{
    MemMessageType ty = msg->getType();
    uint64_t req_id = msg->requestId;
    uint64_t addr = msg->address;
    uint16_t len = msg->lengthBytes;
    uint16_t srcId = msg->sourceId;
    uint16_t dstId = msg->targetId;

    switch (ty) {
        case MemMessageType::kReadReq: {
            if (!m_onReadReq.IsNull()) {
                m_onReadReq(srcId, dstId, req_id, addr, len);
            }
            break;
        }

        case MemMessageType::kWriteReq:
        case MemMessageType::kWritePosted: {
            Ptr<Packet> data = PacketFromBytes_((const uint8_t*)msg->payload, len);
            bool posted = (ty == MemMessageType::kWritePosted);

            if (!m_onWriteReq.IsNull()) {
                m_onWriteReq(srcId, dstId, req_id, addr, data, posted);
            }
            break;
        }

        case MemMessageType::kReadResp: {
            Ptr<Packet> data = PacketFromBytes_((const uint8_t*)msg->payload, len);

            if (!m_onReadResp.IsNull()) {
                m_onReadResp(req_id, data);
            }
            break;
        }

        case MemMessageType::kWriteResp: {
            if (!m_onWriteResp.IsNull()) {
                m_onWriteResp(req_id);
            }
            break;
        }

        default:
            NS_ABORT_MSG("UbsimMemDev: unsupported mem msg type " << unsigned(ty));
    }
    UbsimNetworkControlBridge::Get().RecordIngress(srcId, dstId);
}

bool UbsimMemDev::poll(uint64_t currentTs)
{
    ReceiveStatus status = ReceiveStatus::kEmpty;
    MemMessage* msg = ubsimPort.receive(currentTs, &status);
    if (!msg) {
        return false;
    }

    if (msg->isSync()) {
        // 忽略纯Sync消息
        return false;
    }
    if (msg->isTerminate()) {
        // 收到结束消息，将 is_terminated 设置为 true
        is_terminated = true;
        return false;
    }
    // 处理读写请求或响应包
    processMsg(msg);
    return true;
}

void UbsimMemDev::processInput()
{
    if (is_terminated) {
        return;
    }


    uint64_t now = curTick();

    if (is_sync_enabled) {
        // 如果是开启了同步模式，首先应该发送同步包，和外部端口仿真器的时序一致.
        while (!ubsimPort.emitSync(now)) {
            // 如果因为缓冲区满了发送失败，应该持续尝试
        }
        uint64_t nextTs;
        uint32_t polls = 0;
        while (polls++ < kProcessInputPollBudget && (nextTs = ubsimPort.safeTimestamp(now)) <= now) {
            // 在安全时间允许的情况下，不断处理新的消息
            poll(now);
    if (is_terminated) {
                return;
            }
        }
        if (polls > kProcessInputPollBudget) {
            inEvent = Simulator::Schedule(PicoSeconds(1), &UbsimMemDev::processInput, this);
            return;
        }
        inEvent = Simulator::Schedule(PicoSeconds(nextTs - now), &UbsimMemDev::processInput, this);
    } else {
        uint32_t polls = 0;
        while (polls++ < kProcessInputPollBudget && poll(now)) {
            if (is_terminated) {
                return;
            }
        }
        if (polls > kProcessInputPollBudget) {
            inEvent = Simulator::Schedule(PicoSeconds(1), &UbsimMemDev::processInput, this);
            return;
        }
        // 如果是非同步模式，直接在指定的同步间隔时间上不断去处理新消息即可
        inEvent = Simulator::Schedule(PicoSeconds(pollInterval), &UbsimMemDev::processInput, this);
    }
}

void UbsimMemDev::startProcess()
{
    inEvent = Simulator::Schedule(PicoSeconds(1), &UbsimMemDev::processInput, this);
}

}  // namespace ubsim
}  // namespace ns3
