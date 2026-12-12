/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include "ubsim-network-control.h"

#include "ubsim-memdev.h"

#include "ns3/log.h"
#include "ns3/simulator.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <iostream>
#include <sstream>
#include <stdexcept>

#include <zmq.h>

namespace ns3 {
namespace ubsim {

namespace {
constexpr uint64_t kMaxControlAdvancePs = 10000;
}

NS_LOG_COMPONENT_DEFINE("UbsimNetworkControlBridge");

UbsimNetworkControlBridge& UbsimNetworkControlBridge::Get()
{
    static UbsimNetworkControlBridge bridge;
    return bridge;
}

UbsimNetworkControlBridge::UbsimNetworkControlBridge() = default;

UbsimNetworkControlBridge::~UbsimNetworkControlBridge()
{
    Stop();
}

bool UbsimNetworkControlBridge::Bind(const std::string& endpoint)
{
    if (bound_) {
        return true;
    }

    context_ = zmq_ctx_new();
    if (!context_) {
        NS_LOG_ERROR("failed to create ZMQ context for UBSIM network control bridge");
        return false;
    }

    socket_ = zmq_socket(context_, ZMQ_REP);
    if (!socket_) {
        NS_LOG_ERROR("failed to create ZMQ REP socket: " << std::strerror(errno));
        zmq_ctx_term(context_);
        context_ = nullptr;
        return false;
    }

    int linger = 0;
    zmq_setsockopt(socket_, ZMQ_LINGER, &linger, sizeof(linger));
    if (zmq_bind(socket_, endpoint.c_str()) != 0) {
        NS_LOG_ERROR("failed to bind UBSIM network endpoint " << endpoint << ": " << std::strerror(errno));
        zmq_close(socket_);
        zmq_ctx_term(context_);
        socket_ = nullptr;
        context_ = nullptr;
        return false;
    }

    bound_ = true;
    shutdown_ = false;
    NS_LOG_INFO("UBSIM network control bridge bound at " << endpoint);
    return true;
}

void UbsimNetworkControlBridge::Serve()
{
    if (!bound_) {
        throw std::runtime_error("UBSIM network control bridge is not bound");
    }

    while (!shutdown_) {
        char buffer[8192];
        int received = zmq_recv(socket_, buffer, sizeof(buffer) - 1, 0);
        if (received < 0) {
            if (errno == EINTR) {
                continue;
            }
            NS_LOG_ERROR("UBSIM network control recv failed: " << std::strerror(errno));
            continue;
        }

        buffer[received] = '\0';
        std::string reply = HandleCommand(std::string(buffer, static_cast<size_t>(received)));
        zmq_send(socket_, reply.data(), reply.size(), 0);
    }
}

void UbsimNetworkControlBridge::Stop()
{
    shutdown_ = true;
    if (boundaryEvent_.IsPending()) {
        Simulator::Cancel(boundaryEvent_);
    }
    if (consumeEvent_.IsPending()) {
        Simulator::Cancel(consumeEvent_);
    }
    if (socket_) {
        zmq_close(socket_);
        socket_ = nullptr;
    }
    if (context_) {
        zmq_ctx_term(context_);
        context_ = nullptr;
    }
    bound_ = false;
}

bool UbsimNetworkControlBridge::IsBound() const
{
    return bound_;
}

void UbsimNetworkControlBridge::RegisterMemDev(UbsimMemDev* dev)
{
    if (!dev) {
        return;
    }
    if (std::find(memDevs_.begin(), memDevs_.end(), dev) == memDevs_.end()) {
        memDevs_.push_back(dev);
    }
}

void UbsimNetworkControlBridge::UnregisterMemDev(UbsimMemDev* dev)
{
    memDevs_.erase(std::remove(memDevs_.begin(), memDevs_.end(), dev), memDevs_.end());
}

void UbsimNetworkControlBridge::RecordIngress(uint16_t src, uint16_t dst)
{
    (void)src;
    (void)dst;
    workPending_ = true;
    ++pendingTasks_;
}

void UbsimNetworkControlBridge::RecordDelivery(uint16_t src, uint16_t dst)
{
    (void)src;
    if (pendingTasks_ > 0) {
        --pendingTasks_;
    }
    ++readyDeliveries_;
    deliveryLatched_ = true;
    if (dst == 0) {
        ++arrivedHost0_;
    } else if (dst == 1) {
        ++arrivedHost1_;
    }
    // Coalesce arrivals within the current control slice. Stopping ns-3 for
    // every packet creates a storm of REQ/REP round trips under multi-gem5.
    workPending_ = true;
}

void UbsimNetworkControlBridge::ConsumeLatchedDeliveries()
{
    deliveryLatched_ = false;
}

void UbsimNetworkControlBridge::MarkWorkPending()
{
    workPending_ = true;
    ++pendingTasks_;
}

void UbsimNetworkControlBridge::PollMemDevs(uint32_t maxRounds)
{
    const uint64_t now = NowPs();
    bool progressed = true;
    uint32_t guard = 0;
    while (progressed && guard++ < maxRounds) {
        progressed = false;
        for (auto* dev : memDevs_) {
            if (dev && dev->poll(now)) {
                progressed = true;
            }
        }
    }
}

std::string UbsimNetworkControlBridge::HandleCommand(const std::string& request)
{
    std::string type;
    Fields fields = ParseFields(request, &type);
    if (type == "CTRL_QUERY") {
        return HandleQuery();
    }
    if (type == "CTRL_START_NET") {
        return HandleStartNet(fields);
    }
    if (type == "CTRL_STEP") {
        return HandleStep(fields);
    }
    if (type == "CTRL_ACK_DELIVERIES") {
        return HandleAckDeliveries();
    }
    if (type == "CTRL_CONSUME_DELIVERIES") {
        return HandleConsumeDeliveries();
    }
    if (type == "CTRL_SHUTDOWN") {
        return HandleShutdown();
    }
    return Encode("CTRL_ERROR", {{"error", "unsupported command: " + type}, {"sim_time", std::to_string(NowPs())}});
}

std::string UbsimNetworkControlBridge::HandleQuery()
{
    // Keep CTRL_QUERY cheap and non-blocking. Draining memdevs here can make
    // the REP handler run for a long time under multi-gem5 traffic and cause
    // the Python REQ side to time out, corrupting the REQ/REP state machine.
    return BuildStatusReply("CTRL_ACK", "query");
}

std::string UbsimNetworkControlBridge::HandleStartNet(const Fields& fields)
{
    if (readyDeliveries_ > 0 || arrivedHost0_ > 0 || arrivedHost1_ > 0) {
        return BuildStartReply("ARRIVAL", "host-visible delivery is already ready");
    }

    const uint64_t ticks = ReadUint64(fields, "ticks", 0);
    if (ticks == 0) {
        return BuildStartReply("BOUNDARY", "zero-length network advance");
    }

    const uint64_t startPs = NowPs();
    const uint64_t requestedBoundaryPs = startPs + ticks;
    AdvanceOneSlice(ticks, requestedBoundaryPs);

    std::string result = "BOUNDARY";
    std::string detail = "network reached requested boundary";
    if (stoppedForArrival_ || readyDeliveries_ > 0 || arrivedHost0_ > 0 || arrivedHost1_ > 0) {
        result = "ARRIVAL";
        detail = "host-visible delivery arrived before boundary";
    } else if (NowPs() < requestedBoundaryPs) {
        detail = "network reached control slice before requested boundary";
    } else if (!stoppedForBoundary_ && NowPs() == startPs) {
        detail = "network run returned without time progress";
    }

    workPending_ = (pendingTasks_ > 0 || NowPs() < requestedBoundaryPs || readyDeliveries_ > 0 || arrivedHost0_ > 0 || arrivedHost1_ > 0);
    return BuildStartReply(result, detail);
}

std::string UbsimNetworkControlBridge::HandleStep(const Fields& fields)
{
    if (ReadUint64(fields, "ack_previous", 0) != 0) {
        ClearReportedArrivals();
        ConsumeDeliveriesNow();
    }

    if (readyDeliveries_ > 0 || arrivedHost0_ > 0 || arrivedHost1_ > 0) {
        return BuildStartReply("ARRIVAL", "host-visible delivery is already ready");
    }

    const uint64_t ticks = ReadUint64(fields, "ticks", 0);
    if (ticks == 0) {
        return BuildStartReply("BOUNDARY", "zero-length network advance");
    }

    const uint64_t startPs = NowPs();
    const uint64_t requestedBoundaryPs = startPs + ticks;
    uint64_t guard = 0;
    while (NowPs() < requestedBoundaryPs && readyDeliveries_ == 0 && arrivedHost0_ == 0 && arrivedHost1_ == 0) {
        const uint64_t remaining = requestedBoundaryPs - NowPs();
        AdvanceOneSlice(remaining, requestedBoundaryPs);
        if (++guard > 100000 || NowPs() == startPs) {
            break;
        }
    }

    std::string result = "BOUNDARY";
    std::string detail = "network reached requested boundary";
    if (stoppedForArrival_ || readyDeliveries_ > 0 || arrivedHost0_ > 0 || arrivedHost1_ > 0) {
        result = "ARRIVAL";
        detail = "host-visible delivery arrived before boundary";
    } else if (NowPs() < requestedBoundaryPs) {
        detail = "network reached control slice before requested boundary";
    }

    workPending_ = (pendingTasks_ > 0 || NowPs() < requestedBoundaryPs || readyDeliveries_ > 0 || arrivedHost0_ > 0 || arrivedHost1_ > 0);
    return BuildStartReply(result, detail);
}

std::string UbsimNetworkControlBridge::HandleAckDeliveries()
{
    ClearReportedArrivals();
    ConsumeDeliveriesNow();
    return BuildStatusReply("CTRL_ACK", "ack_deliveries");
}

std::string UbsimNetworkControlBridge::HandleConsumeDeliveries()
{
    ConsumeLatchedDeliveries();
    ClearReportedArrivals();
    ConsumeDeliveriesNow();
    return BuildStatusReply("CTRL_ACK", "consume_deliveries");
}

void UbsimNetworkControlBridge::ScheduleConsumeDeliveries()
{
    if (consumeEvent_.IsPending()) {
        return;
    }
    consumeEvent_ = Simulator::ScheduleNow(&UbsimNetworkControlBridge::ConsumeDeliveriesEvent, this);
}

void UbsimNetworkControlBridge::AdvanceOneSlice(uint64_t ticks, uint64_t requestedBoundaryPs)
{
    advancing_ = true;
    stoppedForArrival_ = false;
    stoppedForBoundary_ = false;
    const uint64_t scheduledTicks = std::min(ticks, kMaxControlAdvancePs);
    boundaryEvent_ = Simulator::Schedule(PicoSeconds(scheduledTicks), &UbsimNetworkControlBridge::StopForBoundary, this);
    Simulator::Run();
    if (boundaryEvent_.IsPending()) {
        Simulator::Cancel(boundaryEvent_);
    }
    advancing_ = false;
    if (NowPs() >= requestedBoundaryPs) {
        stoppedForBoundary_ = true;
    }
}

void UbsimNetworkControlBridge::ConsumeDeliveriesEvent()
{
    ConsumeDeliveriesNow();
}

void UbsimNetworkControlBridge::ConsumeDeliveriesNow()
{
    PollMemDevs();
}

std::string UbsimNetworkControlBridge::HandleShutdown()
{
    shutdown_ = true;
    if (advancing_) {
        Simulator::Stop();
    }
    return BuildStatusReply("CTRL_ACK", "shutdown");
}

std::string UbsimNetworkControlBridge::BuildStatusReply(const std::string& type, const std::string& operation) const
{
    const uint64_t reportedReady = deliveryLatched_ ? std::max<uint64_t>(1, readyDeliveries_) : readyDeliveries_;
    Fields fields = {
        {"name", "ns3-ub"},
        {"operation", operation},
        {"sim_time", std::to_string(NowPs())},
        {"state", advancing_ ? "RUNNING" : "PAUSED"},
        {"work_pending", workPending_ ? "1" : "0"},
        {"pending_tasks", std::to_string(pendingTasks_)},
        {"ready_deliveries", std::to_string(reportedReady)},
        {"arrived_host0", std::to_string(arrivedHost0_)},
        {"arrived_host1", std::to_string(arrivedHost1_)},
    };
    return Encode(type, fields);
}

std::string UbsimNetworkControlBridge::BuildStartReply(const std::string& result, const std::string& detail) const
{
    const uint64_t reportedReady = deliveryLatched_ ? std::max<uint64_t>(1, readyDeliveries_) : readyDeliveries_;
    Fields fields = {
        {"name", "ns3-ub"},
        {"result", result},
        {"sim_time", std::to_string(NowPs())},
        {"work_pending", workPending_ ? "1" : "0"},
        {"pending_tasks", std::to_string(pendingTasks_)},
        {"ready_deliveries", std::to_string(reportedReady)},
        {"detail", detail},
    };
    return Encode("CTRL_STOP_NET", fields);
}

void UbsimNetworkControlBridge::StopForBoundary()
{
    stoppedForBoundary_ = true;
    if (advancing_) {
        Simulator::Stop();
    }
}

void UbsimNetworkControlBridge::StopForArrival()
{
    stoppedForArrival_ = true;
    if (advancing_) {
        Simulator::Stop();
    }
}

void UbsimNetworkControlBridge::ClearReportedArrivals()
{
    readyDeliveries_ = 0;
    arrivedHost0_ = 0;
    arrivedHost1_ = 0;
    if (pendingTasks_ == 0) {
        workPending_ = false;
    }
}

UbsimNetworkControlBridge::Fields UbsimNetworkControlBridge::ParseFields(const std::string& request, std::string* type)
{
    Fields fields;
    std::stringstream ss(request);
    std::string item;
    if (std::getline(ss, item, '\t')) {
        *type = item;
    }
    while (std::getline(ss, item, '\t')) {
        const auto pos = item.find('=');
        if (pos == std::string::npos) {
            continue;
        }
        fields[item.substr(0, pos)] = item.substr(pos + 1);
    }
    return fields;
}

std::string UbsimNetworkControlBridge::Encode(const std::string& type, const Fields& fields)
{
    std::string encoded = type;
    for (const auto& item : fields) {
        encoded += "\t";
        encoded += item.first;
        encoded += "=";
        encoded += item.second;
    }
    return encoded;
}

uint64_t UbsimNetworkControlBridge::ReadUint64(const Fields& fields, const std::string& key, uint64_t defaultValue)
{
    auto it = fields.find(key);
    if (it == fields.end()) {
        return defaultValue;
    }
    try {
        return std::stoull(it->second);
    } catch (...) {
        return defaultValue;
    }
}

uint64_t UbsimNetworkControlBridge::NowPs()
{
    return Simulator::Now().ToInteger(Time::PS);
}

}  // namespace ubsim
}  // namespace ns3
