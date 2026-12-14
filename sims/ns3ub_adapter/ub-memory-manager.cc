#include "ub-memory-manager.h"
#include "ns3/simulator.h"
#include "ns3/ub-controller.h"
#include "ns3/ubsim-network-control.h"

#include <algorithm>
#include <iostream>

#include <map>
#include <string>
#include <vector>

namespace ns3 {

NS_LOG_COMPONENT_DEFINE("UbMemoryManager");
NS_OBJECT_ENSURE_REGISTERED(UbMemoryManager);

std::atomic<uint32_t> UbMemoryManager::m_taskId{0};


namespace {
std::map<std::string, ns3::Ptr<ns3::Packet>> g_remoteStorePayloads;

struct ShadowStoreEntry {
    uint64_t addr = 0;
    std::vector<uint8_t> bytes;
};

std::map<uint32_t, std::vector<ShadowStoreEntry>> g_committedStores;

std::string StorePayloadKey(uint32_t src, uint32_t dst, uint64_t addr, uint32_t size)
{
    return std::to_string(src) + ":" + std::to_string(dst) + ":" +
           std::to_string(addr) + ":" + std::to_string(size);
}

bool IsMailboxReadyFlagAddress(uint64_t addr)
{
    const uint64_t offset = addr & 0xfffULL;
    return offset == 0 || offset == 0x800ULL;
}

bool IsMailboxShadowAddress(uint64_t addr)
{
    return addr >= 0x70000000ULL && addr < 0x70020000ULL;
}

void RememberCommittedStore(uint32_t node, uint64_t addr, ns3::Ptr<ns3::Packet> packet)
{
    if (!packet || packet->GetSize() == 0) {
        return;
    }
    std::vector<uint8_t> bytes(packet->GetSize());
    packet->CopyData(bytes.data(), bytes.size());
    auto& entries = g_committedStores[node];
    for (auto& entry : entries) {
        if (entry.addr == addr) {
            entry.bytes = std::move(bytes);
            return;
        }
    }
    entries.push_back(ShadowStoreEntry{addr, std::move(bytes)});
}

ns3::Ptr<ns3::Packet> LookupCommittedStore(uint32_t node, uint64_t addr, uint32_t size)
{
    auto it = g_committedStores.find(node);
    if (it == g_committedStores.end() || size == 0) {
        return nullptr;
    }
    for (const auto& entry : it->second) {
        const uint64_t start = entry.addr;
        const uint64_t end = entry.addr + entry.bytes.size();
        if (addr >= start && addr + size <= end) {
            std::vector<uint8_t> bytes(size);
            const uint64_t offset = addr - start;
            std::copy(entry.bytes.begin() + offset, entry.bytes.begin() + offset + size, bytes.begin());
            return ns3::Create<ns3::Packet>(bytes.data(), size);
        }
    }
    return nullptr;
}

struct DeliveryState {
    uint32_t pendingWrites = 0;
    bool readyFlagCompleted = false;
};

std::map<std::string, DeliveryState> g_deliveryStates;

uint64_t MailboxSlotBase(uint64_t addr)
{
    uint64_t slot = addr & ~0xfffULL;
    if ((addr & 0xfffULL) >= 0x800ULL) {
        slot += 0x800ULL;
    }
    return slot;
}

std::string DeliveryKey(uint32_t src, uint32_t dst, uint64_t addr)
{
    return std::to_string(src) + ":" + std::to_string(dst) + ":" +
           std::to_string(MailboxSlotBase(addr));
}

void MarkWriteIssued(uint32_t src, uint32_t dst, uint64_t addr)
{
    g_deliveryStates[DeliveryKey(src, dst, addr)].pendingWrites++;
}

void MarkWriteCompleted(uint32_t src, uint32_t dst, uint64_t addr)
{
    const std::string key = DeliveryKey(src, dst, addr);
    auto& state = g_deliveryStates[key];
    if (state.pendingWrites > 0) {
        state.pendingWrites--;
    }
    if (IsMailboxReadyFlagAddress(addr)) {
        state.readyFlagCompleted = true;
    }
    if (state.readyFlagCompleted && state.pendingWrites == 0) {
        std::cerr << "OD_STORE_COMMITTED src=" << src << " dst=" << dst
                  << " addr=0x" << std::hex << addr << std::dec
                  << " node=" << " pending=" << state.pendingWrites << std::endl;
        NS_LOG_UNCOND("OD_DELIVERY_READY src=" << src << " dst=" << dst
                      << " addr=0x" << std::hex << addr << std::dec);
        ubsim::UbsimNetworkControlBridge::Get().RecordDelivery(
            static_cast<uint16_t>(src),
            static_cast<uint16_t>(dst));
        g_deliveryStates.erase(key);
    }
}
}


TypeId UbMemoryManager::GetTypeId(void)
{
    static TypeId tid = TypeId("ns3::UbMemoryManager")
                            .SetParent<Object>()
                            .SetGroupName("UnifiedBus")
                            .AddAttribute("TargetExecutionDelay",
                                          "Fixed target processing time per native LD/ST request.",
                                          TimeValue(NanoSeconds(66)),
                                          MakeTimeAccessor(&UbMemoryManager::m_processingDelay),
                                          MakeTimeChecker(Seconds(0)))
                            .AddAttribute("UseUbsimMemDev",
                                          "Whether to use ubsim memdev for memory operations.",
                                          BooleanValue(false),
                                          MakeBooleanAccessor(&UbMemoryManager::m_useUbsimMemDev),
                                          MakeBooleanChecker())
                            .AddAttribute("UseUbSimUpperDev",
                                          "Whether to use ubsim upper dev for upper memory operations.",
                                          BooleanValue(false),
                                          MakeBooleanAccessor(&UbMemoryManager::m_useUbsimUpperDev),
                                          MakeBooleanChecker());
    return tid;
}


UbMemoryManager::UbMemoryManager()
{
    NS_LOG_FUNCTION(this);
}

UbMemoryManager::~UbMemoryManager()
{
    NS_LOG_FUNCTION(this);
}

void UbMemoryManager::DoInitialize(void)
{
    Object::DoInitialize();
    
    Ptr<UbController> ubCtrl = m_node->GetObject<UbController>();
    Ptr<UbFunction> ubFunc = ubCtrl->GetUbFunction();
    Ptr<UbApiLdst> ubApiLdst = ubFunc->GetUbLdst();
    ubApiLdst->SetClientCallback(MakeCallback(&UbMemoryManager::HandleTaskCompletion, this));
    
    if (m_useUbsimMemDev && m_node && !m_memDev) {
        if (InitializeUbsimMemDev_()) {
            m_initializedUbsimMemDev = true;
            NS_LOG_INFO("UbsimMemDev initialized in DoInitialize, node id=" << m_node->GetId());
        } else {
            NS_LOG_WARN("Failed to initialize UbsimMemDev in DoInitialize, node id=" << m_node->GetId());
        }
    } else if (m_useUbsimMemDev && !m_node) {
        NS_LOG_WARN("UseUbsimMemDev is true but m_node is not set!");
    }

    // 上游dev
    if (m_useUbsimUpperDev && m_node && !m_upperDev) {
        if (InitializeUbsimUpperDev_()) {
            NS_LOG_INFO("UbsimUpperDev initialized in DoInitialize, node id=" << m_node->GetId());
        } else {
            NS_LOG_WARN("Failed to initialize UbsimUpperDev in DoInitialize, node id=" << m_node->GetId());
        }
    } else if (m_useUbsimUpperDev && !m_node) {
        NS_LOG_WARN("UbsimUpperDev is true but m_node is not set!");
    }
}

// DoInitialize is intentionally not overridden here; ubsim memdev initialization
// is performed lazily in ProcessMemorySegment when attributes and node are ready.

void UbMemoryManager::SetNode(Ptr<Node> node)
{
    m_node = node;
}

bool UbMemoryManager::InitializeUbsimMemDev_()
{
    m_memDev = CreateObject<ubsim::UbsimMemDev>();
    // 规定前面的 0.....GetId()-1 端口用来 mem 端口，GetId()........2GetId()-1 用来上游（gem5）端口 
    NS_LOG_DEBUG("Initializing UbsimMemDev with PortName: mem-" << m_node->GetId());
    m_memDev->SetReadRespCallback([this](uint64_t req_id, Ptr<Packet> data) {
        auto it = m_requestContexts.find(req_id);
        if (it != m_requestContexts.end()) {
            NS_LOG_DEBUG("Received READ_RESP: req_id=" << req_id << ", data size=" << data->GetSize());
            if (it->second.type == static_cast<uint8_t>(TaOpcode::TA_OPCODE_READ)) {
                Ptr<Packet> shadow = LookupCommittedStore(it->second.dst, it->second.address, it->second.size);
                if (shadow) {
                    data = shadow;
                }
            }
            if (it->second.taskId != 0) {
                uint32_t taskId = it->second.taskId;
                m_requestContexts.erase(it);
                CompleteTask(taskId, data);
                return;
            }
            // 将 data 写入原始 packet
            Ptr<Packet> originalPacket = it->second.packet;
            if(data->GetSize() == it->second.size) {
                originalPacket->AddAtEnd(data); // 添加响应数据
            } else {
                NS_LOG_WARN("READ_RESP data size mismatch: expected=" << it->second.size << ", received=" << data->GetSize());
            }
            // 调用回调
            it->second.callback(originalPacket);
            m_requestContexts.erase(it);
        } else {
            NS_LOG_WARN("Received READ_RESP for unknown req_id=" << req_id);
        }
    });
    m_memDev->SetWriteRespCallback([this](uint64_t req_id) {
        auto it = m_requestContexts.find(req_id);
        if (it != m_requestContexts.end()) {
            std::cerr << "OD_WRITE_RESP req_id=" << req_id << " node=" << m_node->GetId()
                      << " addr=0x" << std::hex << it->second.address << std::dec
                      << " src=" << it->second.src << " dst=" << it->second.dst << std::endl;
            NS_LOG_DEBUG("Received WRITE_RESP: req_id=" << req_id);
            if (it->second.type == static_cast<uint8_t>(TaOpcode::TA_OPCODE_WRITE)) {
                RememberCommittedStore(it->second.dst, it->second.address, it->second.writePayload);
                MarkWriteCompleted(it->second.src, it->second.dst, it->second.address);
            }
            if (it->second.taskId != 0) {
                uint32_t taskId = it->second.taskId;
                m_requestContexts.erase(it);
                CompleteTask(taskId, nullptr);
                return;
            }
            it->second.callback(it->second.packet);
            m_requestContexts.erase(it);
        } else {
            NS_LOG_WARN("Received WRITE_RESP for unknown req_id=" << req_id);
        }
    });

    // 如果m_useUbsimUpperDev为false，表示未启用上游/下游组件模式，采用现有dev的直接转发逻辑
    if (!m_useUbsimUpperDev) {
        m_memDev->SetReadReqCallback([this](uint16_t srcId, uint16_t dstId, uint64_t req_id, uint64_t addr, uint16_t len) {
            uint32_t currentId = ++m_taskId;
            m_taskIdForRequest[currentId] = RequestInfo{UbMemOperationType::LOAD, req_id, addr, len, static_cast<uint32_t>(srcId), static_cast<uint32_t>(dstId), false};
            Ptr<UbController> ubCtrl = m_node->GetObject<UbController>();
            Ptr<UbFunction> ubFunc = ubCtrl->GetUbFunction();

            uint32_t srcNodeId = m_node->GetId();
            uint32_t destNodeId = dstId;
            uint32_t threadId  = 0;
            NS_LOG_DEBUG("[LOAD Task Received] node[" << m_node->GetId() << "] Different source and destination, use ub transfer. taskid=" << currentId
                            << ", src=" << srcNodeId
                            << ", dest=" << destNodeId
                            << ", addr=0x" << std::hex << std::uppercase << addr << std::dec);
            NS_LOG_DEBUG("HostDev received READ_REQ: req_id=" << req_id << " unique_task_id=" << currentId << ", addr=" << addr << " src=" << srcNodeId << " dest=" << destNodeId << ", len=" << len);
            ubFunc->PushLdstTask(srcNodeId, destNodeId, len, addr, currentId, UbMemOperationType::LOAD, threadId);
        });
        m_memDev->SetWriteReqCallback([this](uint16_t srcId, uint16_t dstId, uint64_t req_id, uint64_t addr, Ptr<Packet> data, bool posted) {
            uint32_t currentId = ++m_taskId;
            uint32_t srcNodeId = m_node->GetId();
            uint32_t destNodeId = dstId;
            m_taskIdForRequest[currentId] = RequestInfo{UbMemOperationType::STORE, req_id, addr, static_cast<uint16_t>(data->GetSize()), srcNodeId, destNodeId, posted};
            Ptr<UbController> ubCtrl = m_node->GetObject<UbController>();
            Ptr<UbFunction> ubFunc = ubCtrl->GetUbFunction();

            uint32_t threadId  = 0;
            NS_LOG_DEBUG("[STORE Task Received] node[" << m_node->GetId() << "] Different source and destination, use ub transfer. taskid=" << currentId
                            << ", src=" << srcNodeId 
                            << ", dest=" << destNodeId
                            << ", addr=0x" << std::hex << std::uppercase << addr << std::dec
                            << ", posted=" << posted);
            NS_LOG_DEBUG("HostDev received WRITE_REQ: req_id=" << req_id << " unique_task_id=" << currentId << ", addr=" << addr << " src=" << srcNodeId << " dest=" << destNodeId << ", data size=" << data->GetSize() << ", posted=" << posted);
            if (IsMailboxShadowAddress(addr)) {
                RememberCommittedStore(destNodeId, addr, data);
                MarkWriteCompleted(srcNodeId, destNodeId, addr);
                NS_LOG_UNCOND("OD_STORE_SHADOW_FAST src=" << srcNodeId << " dst=" << destNodeId
                              << " addr=0x" << std::hex << std::uppercase << addr << std::dec
                              << " len=" << data->GetSize());
                CompleteTask(currentId, data);
                return;
            }
            ubFunc->PushLdstTask(srcNodeId, destNodeId, data->GetSize(), addr, currentId, UbMemOperationType::STORE, threadId, data);
        });
        // 同时m_upperDev配置为自身，通过自身的mem_port返回消息
        m_upperDev = m_memDev;
    }

    NS_LOG_DEBUG("start m_memDev->init mem-" << m_node->GetId());
    return m_memDev->init("mem-" + std::to_string(m_node->GetId()));
}

bool UbMemoryManager::InitializeUbsimUpperDev_()
{
    m_upperDev = CreateObject<ubsim::UbsimMemDev>();
    // 规定前面的 0.....GetId()-1 端口用来 mem 端口，GetId()........2GetId()-1 用来上游（gem5）端口 
    NS_LOG_DEBUG("Initializing UbsimUpperDev with PortName: mem-" << m_deviceNodes + m_node->GetId());

    m_upperDev->SetReadReqCallback([this](uint16_t srcId, uint16_t dstId, uint64_t req_id, uint64_t addr, uint16_t len) {
        uint32_t currentId = ++m_taskId;
        uint32_t srcNodeId = m_node->GetId();
        uint32_t destNodeId = dstId;
        m_taskIdForRequest[currentId] = RequestInfo{UbMemOperationType::LOAD, req_id, addr, len, srcNodeId, destNodeId, false};
        Ptr<UbController> ubCtrl = m_node->GetObject<UbController>();
        Ptr<UbFunction> ubFunc = ubCtrl->GetUbFunction();

        uint32_t threadId  = 0;
        if (srcNodeId == destNodeId) {
            // 相同的src和dest，需要走本地内存。
            NS_LOG_DEBUG("[LOAD Task Received] node[" << m_node->GetId() << "] Same source and destination, use local memory. taskid=" << currentId
                            << ", src=" << srcNodeId 
                            << ", dest=" << destNodeId 
                            << ", addr=0x" << std::hex << std::uppercase << addr << std::dec);
            Ptr<Packet> p = GenLocalPacket(srcNodeId, destNodeId, len, addr, currentId, UbMemOperationType::LOAD, threadId);
            ProcessMemorySegment(len, static_cast<uint8_t>(TaOpcode::TA_OPCODE_READ), addr, srcNodeId, destNodeId, p, MakeCallback(&UbMemoryManager::HandleLocalTaskCompletion, this), currentId);
            return;
        } else {
            NS_LOG_DEBUG("[LOAD Task Received] node[" << m_node->GetId() << "] Different source and destination, use ub transfer. taskid=" << currentId
                            << ", src=" << srcNodeId
                            << ", dest=" << destNodeId
                            << ", addr=0x" << std::hex << std::uppercase << addr << std::dec);
        }
        NS_LOG_DEBUG("HostDev received READ_REQ: req_id=" << req_id << " unique_task_id=" << currentId << ", addr=" << addr << " src=" << srcNodeId << " dest=" << destNodeId << ", len=" << len);
        ubFunc->PushLdstTask(srcNodeId, destNodeId, len, addr, currentId, UbMemOperationType::LOAD, threadId);
    });

    m_upperDev->SetWriteReqCallback([this](uint16_t srcId, uint16_t dstId, uint64_t req_id, uint64_t addr, Ptr<Packet> data, bool posted) {
        uint32_t currentId = ++m_taskId;
        uint32_t srcNodeId = m_node->GetId();
        uint32_t destNodeId = dstId;
        m_taskIdForRequest[currentId] = RequestInfo{UbMemOperationType::STORE, req_id, addr, static_cast<uint16_t>(data->GetSize()), srcNodeId, destNodeId, posted};
        Ptr<UbController> ubCtrl = m_node->GetObject<UbController>();
        Ptr<UbFunction> ubFunc = ubCtrl->GetUbFunction();

        uint32_t threadId  = 0;
        if (srcNodeId == destNodeId) {
            NS_LOG_DEBUG("[STORE Task Received] node[" << m_node->GetId() << "] Same source and destination, use local ramulator. taskid=" << currentId
                            << ", src=" << srcNodeId 
                            << ", dest=" << destNodeId
                            << ", addr=0x" << std::hex << std::uppercase << addr << std::dec
                            << ", posted=" << posted);
            Ptr<Packet> p = data->Copy();
            ProcessMemorySegment(data->GetSize(), static_cast<uint8_t>(TaOpcode::TA_OPCODE_WRITE), addr, srcNodeId, destNodeId, p, MakeCallback(&UbMemoryManager::HandleLocalTaskCompletion, this), currentId);
            return;
        } else {
            NS_LOG_DEBUG("[STORE Task Received] node[" << m_node->GetId() << "] Different source and destination, use ub transfer. taskid=" << currentId
                            << ", src=" << srcNodeId 
                            << ", dest=" << destNodeId
                            << ", addr=0x" << std::hex << std::uppercase << addr << std::dec
                            << ", posted=" << posted);
        }
        NS_LOG_DEBUG("HostDev received WRITE_REQ: req_id=" << req_id << " unique_task_id=" << currentId << ", addr=" << addr << " src=" << srcNodeId << " dest=" << destNodeId << ", data size=" << data->GetSize() << ", posted=" << posted);
        if (IsMailboxShadowAddress(addr)) {
            RememberCommittedStore(destNodeId, addr, data);
            MarkWriteCompleted(srcNodeId, destNodeId, addr);
            NS_LOG_UNCOND("OD_STORE_SHADOW_FAST src=" << srcNodeId << " dst=" << destNodeId
                          << " addr=0x" << std::hex << std::uppercase << addr << std::dec
                          << " len=" << data->GetSize());
            CompleteTask(currentId, data);
            return;
        }
        if (data && data->GetSize() > 0) {
            g_remoteStorePayloads[StorePayloadKey(srcNodeId, destNodeId, addr, data->GetSize())] = data->Copy();
        }
        ubFunc->PushLdstTask(srcNodeId, destNodeId, data->GetSize(), addr, currentId, UbMemOperationType::STORE, threadId, data);
    });
    return m_upperDev->init("mem-" + std::to_string(m_deviceNodes + m_node->GetId()));
}

Ptr<Packet> UbMemoryManager::GenLocalPacket(uint32_t src, uint32_t dest, uint32_t size, uint64_t address, uint32_t taskId,
                            UbMemOperationType type, uint32_t threadId) {
    Ptr<UbController> ubCtrl = m_node->GetObject<UbController>();
    Ptr<UbFunction> ubFunc = ubCtrl->GetUbFunction();
    Ptr<UbApiLdst> ubApiLdst = ubFunc->GetUbLdst();
    Ptr<UbApiLdstThread> ubApiLdstThread = ubApiLdst->GetUbLdstThreadByThreadId(threadId);

    UintegerValue val;
    ubApiLdst->GetAttribute("StoreRequestSize", val);
    uint32_t storeReqSize = val.Get();
    ubApiLdst->GetAttribute("LoadResponseSize", val);
    uint32_t loadRspSize = val.Get();

    Ptr<UbMemTask> ubMemTask = CreateObject<UbMemTask>();
    ubMemTask->SetSrc(src);
    ubMemTask->SetDest(dest);
    if (type == UbMemOperationType::STORE) {
        ubMemTask->SetSize(size, storeReqSize);
    } else if (type == UbMemOperationType::LOAD) {
        ubMemTask->SetSize(size, loadRspSize);
    } else {
        NS_ASSERT_MSG(0, "task type is wrong");
    }
    ubMemTask->SetAddress(address);
    ubMemTask->SetMemTaskId(taskId);
    ubMemTask->SetType(type);


    uint64_t payloadSize = ubMemTask->GetBytesLeft();

    Ptr<Packet> p = ubApiLdstThread->GenDataPacket(ubMemTask, payloadSize, 0);
    return p;
}


void UbMemoryManager::HandleLocalTaskCompletion(Ptr<Packet> packet) {
    UbDatalinkPacketHeader linkPacketHeader;
    UbCna16NetworkHeader memHeader;
    UbCompactAckTransactionHeader caTaHeader;
    packet->RemoveHeader(linkPacketHeader);
    packet->RemoveHeader(memHeader);
    packet->RemoveHeader(caTaHeader);

    uint32_t taskId = caTaHeader.GetIniTaSsn();
    NS_LOG_DEBUG(this << " Local ramulator task complete, taskId=" << taskId << " caTaHeader: " << caTaHeader);

    HandleTaskCompletion(taskId);
}

void UbMemoryManager::HandleTaskCompletion(uint32_t taskId) {

    CompleteTask(taskId, nullptr);
}

void UbMemoryManager::CompleteTask(uint32_t taskId, Ptr<Packet> readData) {

    RequestInfo reqInfo;
    auto it = m_taskIdForRequest.find(taskId);
    if (it != m_taskIdForRequest.end()) {
        reqInfo = it->second;
        m_taskIdForRequest.erase(it);
    } else {
        NS_LOG_ERROR("Unexpected TaskID received: " << taskId << ". Request may have timed out or is invalid.");
        return;
    }
    
    string logPrefix = "";
    if(reqInfo.op_type == UbMemOperationType::STORE) {
        logPrefix = "[STORE Task Complete] ";
    } else {
        logPrefix = "[LOAD Task Complete] ";
    }

    if (reqInfo.posted) {
        // 不回发响应
        NS_LOG_INFO(logPrefix << "node[" << m_node->GetId() << "] " << "UbApiLdst completed taskid=" << taskId 
                    << " reqId=" << reqInfo.req_id << ", sending response is skipped");
        return;
    }
    // 当UbApiLdst完成一个内存任务时，调用hostDev发送响应
    NS_LOG_INFO(logPrefix << "node[" << m_node->GetId() << "] " << "UbApiLdst completed taskid=" << taskId 
                    << " reqId=" << reqInfo.req_id << ", sending response via HostDev");
    RetryPendingHostResponses_();
    if (!SendHostResponse_(reqInfo, readData)) {
        m_pendingHostResponses.push(PendingHostResponse{reqInfo, readData});
        Simulator::Schedule(MicroSeconds(1), &UbMemoryManager::RetryPendingHostResponses_, this);
        NS_LOG_WARN("HostDev busy, queued response for taskId=" << taskId << " reqId=" << reqInfo.req_id);
    }
}

bool UbMemoryManager::SendHostResponse_(const RequestInfo& reqInfo, Ptr<Packet> readData)
{
    if (reqInfo.op_type == UbMemOperationType::STORE) {
        bool ok = m_upperDev->SendWriteResp(reqInfo.req_id, static_cast<uint16_t>(reqInfo.dst), static_cast<uint16_t>(reqInfo.src));
        if (ok) {
            NS_LOG_DEBUG("Sent WRITE_RESP reqId=" << reqInfo.req_id << " src=" << reqInfo.dst << " dst=" << reqInfo.src);
        }
        return ok;
    }
    if (reqInfo.op_type == UbMemOperationType::LOAD) {
        Ptr<Packet> data = readData ? readData : LookupCommittedStore(reqInfo.dst, reqInfo.addr, reqInfo.len);
        if (!data) {
            data = Create<Packet>(reqInfo.len);
        }
        bool ok = m_upperDev->SendReadResp(reqInfo.req_id, static_cast<uint16_t>(reqInfo.dst), static_cast<uint16_t>(reqInfo.src), data);
        if (ok) {
            NS_LOG_DEBUG("Sent READ_RESP reqId=" << reqInfo.req_id << " src=" << reqInfo.dst << " dst=" << reqInfo.src << ", data size=" << data->GetSize());
        }
        return ok;
    }
    NS_LOG_WARN("Unknown UbMemOperationType");
    return true;
}

void UbMemoryManager::RetryPendingHostResponses_()
{
    while (!m_pendingHostResponses.empty()) {
        PendingHostResponse& pending = m_pendingHostResponses.front();
        if (!SendHostResponse_(pending.reqInfo, pending.readData)) {
            Simulator::Schedule(MicroSeconds(1), &UbMemoryManager::RetryPendingHostResponses_, this);
            return;
        }
        m_pendingHostResponses.pop();
    }
}

void UbMemoryManager::ProcessMemorySegment(uint32_t size, uint8_t type, uint64_t virtualAddress,
                                           uint32_t src, uint32_t dst, Ptr<Packet> packet,
                                           Callback<void, Ptr<Packet>> callback, Ptr<Packet> writePayload)
{
    if (writePayload && writePayload->GetSize() > 0) {
        g_remoteStorePayloads[StorePayloadKey(src, dst, virtualAddress, size)] = writePayload->Copy();
    }
    ProcessMemorySegment(size, type, virtualAddress, src, dst, packet, callback, 0);
}

void UbMemoryManager::ProcessMemorySegment(uint32_t size, uint8_t type, uint64_t virtualAddress, uint32_t src, uint32_t dst, Ptr<Packet> packet, Callback<void, Ptr<Packet>> callback, uint32_t taskId)
{
    // The callback packet's UID indexes UbApiLdst's response context. Keep it
    // intact while carrying the memory write bytes in a separate packet.
    Ptr<Packet> writePayload = packet;
    if (type == static_cast<uint8_t>(TaOpcode::TA_OPCODE_WRITE) && size > 0 && (!packet || packet->GetSize() == 0)) {
        auto payloadIt = g_remoteStorePayloads.find(StorePayloadKey(src, dst, virtualAddress, size));
        if (payloadIt != g_remoteStorePayloads.end()) {
            writePayload = payloadIt->second->Copy();
            g_remoteStorePayloads.erase(payloadIt);
            NS_LOG_DEBUG("Recovered remote STORE payload: size=" << writePayload->GetSize()
                         << " src=" << src << " dst=" << dst
                         << " addr=0x" << std::hex << std::uppercase << virtualAddress << std::dec);
        }
    }

    if(!m_initializedUbsimMemDev || !m_useUbsimMemDev){
        // Schedule内存处理，传递回调函数
        Simulator::Schedule(m_processingDelay,
                        &UbMemoryManager::HandleMemoryProcessing,
                        this, size, packet, callback);

        NS_LOG_DEBUG("Memory processing fixed latency scheduled: Packet: " << packet->GetUid() << ", size: " << size
                    <<" address: " << virtualAddress << " delay: " << m_processingDelay.GetNanoSeconds() << "ns");
        return;
    }

    if (type == static_cast<uint8_t>(TaOpcode::TA_OPCODE_READ)) {
        Ptr<Packet> shadow = LookupCommittedStore(dst, virtualAddress, size);
        if (shadow) {
            NS_LOG_UNCOND("OD_LOAD_SHADOW_HIT node=" << (m_node ? m_node->GetId() : 0)
                          << " src=" << src << " dst=" << dst
                          << " addr=0x" << std::hex << std::uppercase << virtualAddress << std::dec
                          << " len=" << size);
            if (taskId != 0) {
                Simulator::ScheduleNow(&UbMemoryManager::CompleteTask, this, taskId, shadow);
            } else {
                Ptr<Packet> originalPacket = packet;
                originalPacket->AddAtEnd(shadow);
                callback(originalPacket);
            }
            return;
        }
    }

    if (type == static_cast<uint8_t>(TaOpcode::TA_OPCODE_WRITE) &&
        IsMailboxShadowAddress(virtualAddress) && writePayload && writePayload->GetSize() > 0) {
        RememberCommittedStore(dst, virtualAddress, writePayload);
        MarkWriteCompleted(src, dst, virtualAddress);
        NS_LOG_UNCOND("OD_STORE_SHADOW_FAST node=" << (m_node ? m_node->GetId() : 0)
                      << " src=" << src << " dst=" << dst
                      << " addr=0x" << std::hex << std::uppercase << virtualAddress << std::dec
                      << " len=" << size);
        if (taskId != 0) {
            Simulator::ScheduleNow(&UbMemoryManager::CompleteTask, this, taskId, packet);
        } else {
            callback(packet);
        }
        return;
    }

    // 使用ubsim memdev处理内存请求
    uint64_t req_id = packet->GetUid(); // 使用packet的uid作为请求唯一ID
    RequestContext context;
    context.address = virtualAddress;
    context.type = type;
    context.size = size;
    context.src = src;
    context.dst = dst;
    context.packet = packet;
    context.writePayload = writePayload;
    context.callback = callback;
    context.taskId = taskId;
    m_requestContexts[req_id] = context;
    if (type == static_cast<uint8_t>(TaOpcode::TA_OPCODE_WRITE)) {
        MarkWriteIssued(src, dst, virtualAddress);
    }


    ProcessPendingRequests_();
    
    if (type == static_cast<uint8_t>(TaOpcode::TA_OPCODE_READ)) { // 读请求
        bool ok = m_memDev->SendReadReq(req_id, static_cast<uint16_t>(src), static_cast<uint16_t>(dst), virtualAddress, size);
        if (!ok) {
            NS_LOG_WARN("MemDev busy, queuing READ_REQ: req_id=" << req_id);
            m_pendingRequests.push(req_id);
        } else {
            NS_LOG_DEBUG("Sending READ_REQ: req_id=" << req_id << ", src=" << src << ", dst=" << dst << ", size=" << size << ", address=" << virtualAddress);
        }
    } else if (type == static_cast<uint8_t>(TaOpcode::TA_OPCODE_WRITE)) { // 写请求
        bool ok = m_memDev->SendWriteReq(req_id, static_cast<uint16_t>(src), static_cast<uint16_t>(dst), virtualAddress, writePayload, false);
        if (!ok) {
            NS_LOG_WARN("MemDev busy, queuing WRITE_REQ: req_id=" << req_id);
            m_pendingRequests.push(req_id);
        } else {
            NS_LOG_DEBUG("Sending WRITE_REQ: req_id=" << req_id << ", src=" << src << ", dst=" << dst << ", size=" << size << ", address=" << virtualAddress);
        }
    } else {
        NS_LOG_ERROR("Unknown memory request type: " << static_cast<uint32_t>(type));
    }

}


void UbMemoryManager::ProcessPendingRequests_()
{
    while (!m_pendingRequests.empty()) {
        uint64_t req_id = m_pendingRequests.front();
        auto it = m_requestContexts.find(req_id);
        if (it == m_requestContexts.end()) {
            NS_LOG_WARN("Pending request context not found: req_id=" << req_id);
            m_pendingRequests.pop();
            continue;
        }
        RequestContext& context = it->second;
        bool sent = false;
        if (context.type == static_cast<uint8_t>(TaOpcode::TA_OPCODE_READ)) {
            sent = m_memDev->SendReadReq(req_id, static_cast<uint16_t>(context.src), static_cast<uint16_t>(context.dst), context.address, context.size);
        } else if (context.type == static_cast<uint8_t>(TaOpcode::TA_OPCODE_WRITE)) {
            sent = m_memDev->SendWriteReq(req_id, static_cast<uint16_t>(context.src), static_cast<uint16_t>(context.dst), context.address, context.writePayload, false);
        }
        if (sent) {
            NS_LOG_DEBUG("Sent pending request: req_id=" << req_id);
            m_pendingRequests.pop();
        } else {
            // Still busy, exit the loop
            break;
        }
    }

    // Schedule the processing of pending requests again if there are still pending requests
    if (!m_pendingRequests.empty()) {
        Simulator::Schedule(MicroSeconds(1), &UbMemoryManager::ProcessPendingRequests_, this);
    }   
}

void UbMemoryManager::ProcessWqeMemorySegment(Ptr<UbWqeSegment> segment, Callback<void, Ptr<UbWqeSegment>> callback)
{
    NS_LOG_FUNCTION(this);

    // Schedule内存处理，传递回调函数
    Simulator::Schedule(m_processingDelay,
                       &UbMemoryManager::HandleWqeMemoryProcessing,
                       this, segment, callback);

    NS_LOG_DEBUG("Memory processing scheduled segment: " <<
                 " delay: " << m_processingDelay.GetNanoSeconds() << "ns");
}

void UbMemoryManager::HandleMemoryProcessing(uint32_t size, Ptr<Packet> packet, Callback<void, Ptr<Packet>> callback)
{
    NS_LOG_FUNCTION(this << size);

    // 向packet写入指定大小的数据
    NS_LOG_DEBUG("Memory processing completed: Packet: " << packet->GetUid() << ", size: " << size);

    // 回调传入的函数
    if (!callback.IsNull())
    {
        callback(packet);
    }
}

void UbMemoryManager::HandleWqeMemoryProcessing(Ptr<UbWqeSegment> segment, Callback<void, Ptr<UbWqeSegment>> callback)
{
    NS_LOG_FUNCTION(this);

    // 向packet写入指定大小的数据
    NS_LOG_DEBUG("Memory processing segment completed.");

    // 回调传入的函数
    if (!callback.IsNull())
    {
        callback(segment);
    }
}

void UbMemoryManager::SetProcessingDelay(Time delay)
{
    m_processingDelay = delay;
}

void UbMemoryManager::DoDispose()
{
    NS_LOG_FUNCTION(this);
    Object::DoDispose();
}

} // namespace ns3
