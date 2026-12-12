/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#ifndef UBSIM_NETWORK_CONTROL_H_
#define UBSIM_NETWORK_CONTROL_H_

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "ns3/event-id.h"
#include "ns3/nstime.h"

namespace ns3 {
namespace ubsim {

class UbsimMemDev;

class UbsimNetworkControlBridge {
public:
    static UbsimNetworkControlBridge& Get();

    bool Bind(const std::string& endpoint);
    void Serve();
    void Stop();
    bool IsBound() const;

    void RegisterMemDev(UbsimMemDev* dev);
    void UnregisterMemDev(UbsimMemDev* dev);

    void RecordIngress(uint16_t src, uint16_t dst);
    void RecordDelivery(uint16_t src, uint16_t dst);
    void MarkWorkPending();
    void ConsumeLatchedDeliveries();

private:
    UbsimNetworkControlBridge();
    ~UbsimNetworkControlBridge();

    UbsimNetworkControlBridge(const UbsimNetworkControlBridge&) = delete;
    UbsimNetworkControlBridge& operator=(const UbsimNetworkControlBridge&) = delete;

    using Fields = std::unordered_map<std::string, std::string>;

    void PollMemDevs(uint32_t maxRounds = 64);
    std::string HandleCommand(const std::string& request);
    std::string HandleQuery();
    std::string HandleStartNet(const Fields& fields);
    std::string HandleStep(const Fields& fields);
    std::string HandleAckDeliveries();
    std::string HandleConsumeDeliveries();
    void AdvanceOneSlice(uint64_t ticks, uint64_t requestedBoundaryPs);
    void ScheduleConsumeDeliveries();
    void ConsumeDeliveriesEvent();
    void ConsumeDeliveriesNow();
    std::string HandleShutdown();
    std::string BuildStatusReply(const std::string& type, const std::string& operation = "") const;
    std::string BuildStartReply(const std::string& result, const std::string& detail = "") const;
    void StopForBoundary();
    void StopForArrival();
    void ClearReportedArrivals();

    static Fields ParseFields(const std::string& request, std::string* type);
    static std::string Encode(const std::string& type, const Fields& fields);
    static uint64_t ReadUint64(const Fields& fields, const std::string& key, uint64_t defaultValue);
    static uint64_t NowPs();

    void* context_ = nullptr;
    void* socket_ = nullptr;
    bool bound_ = false;
    bool shutdown_ = false;
    bool advancing_ = false;
    bool stoppedForArrival_ = false;
    bool stoppedForBoundary_ = false;
    bool workPending_ = false;
    uint64_t pendingTasks_ = 0;
    uint64_t readyDeliveries_ = 0;
    uint64_t arrivedHost0_ = 0;
    uint64_t arrivedHost1_ = 0;
    bool deliveryLatched_ = false;
    EventId boundaryEvent_;
    EventId consumeEvent_;
    std::vector<UbsimMemDev*> memDevs_;
};

}  // namespace ubsim
}  // namespace ns3

#endif  // UBSIM_NETWORK_CONTROL_H_
