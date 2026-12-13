#ifndef UB_MEMORY_H
#define UB_MEMORY_H
#include "ns3/object.h"
#include "ns3/log.h"
#include "ns3/packet.h"
#include "ns3/nstime.h"
#include "ns3/ub-datatype.h"
#include "ns3/node.h"
#include "ns3/ubsim-memdev.h"

#include <atomic>
#include <queue>
#include <unordered_map>

typedef uint64_t Addr;

namespace ns3 {

    class UbMemoryManager : public Object {
    public:

        UbMemoryManager();
        virtual ~UbMemoryManager();
        static TypeId GetTypeId(void);

        void SetNode(Ptr<Node> node);

        void SetDeviceNodeNum(int deviceNodes) {m_deviceNodes = deviceNodes;};

        void ProcessMemorySegment(uint32_t size, uint8_t type, uint64_t virtualAddress, uint32_t src, uint32_t dst, Ptr<Packet> packet, Callback<void, Ptr<Packet>> callback, uint32_t taskId = 0);
        void ProcessMemorySegment(uint32_t size, uint8_t type, uint64_t virtualAddress, uint32_t src, uint32_t dst, Ptr<Packet> packet, Callback<void, Ptr<Packet>> callback, Ptr<Packet> writePayload);

        void ProcessWqeMemorySegment(Ptr<UbWqeSegment> segment, Callback<void, Ptr<UbWqeSegment>> callback);

        // 设置内存处理延迟
        void SetProcessingDelay(Time delay);

    protected:
        virtual void DoInitialize(void) override;
        virtual void DoDispose(void) override;

    private:
        // 处理内存并回调
        void HandleMemoryProcessing(uint32_t size,  Ptr<Packet> packet, Callback<void, Ptr<Packet>> callback);

        void HandleWqeMemoryProcessing(Ptr<UbWqeSegment> segment, Callback<void, Ptr<UbWqeSegment>> callback);

        Time m_processingDelay;  // 内存处理延迟;

        Ptr<Node> m_node; 
        int m_deviceNodes;
        // ===== ubsim adapter 相关 ====== //

        bool m_useUbsimMemDev = false;
        Ptr<ubsim::UbsimMemDev> m_memDev;
        bool m_initializedUbsimMemDev = false;
        bool InitializeUbsimMemDev_();

        // pending队列部分，用于背压处理
        struct RequestContext {
            Addr address;
            uint8_t type;
            uint32_t size;
            uint32_t src;
            uint32_t dst;
            Ptr<Packet> packet;
            Ptr<Packet> writePayload;
            Callback<void, Ptr<Packet>> callback;
            uint32_t taskId = 0;
        };

        // 内存请求包唯一表示符和具体信息的对应关系
        std::unordered_map<uint64_t, RequestContext> m_requestContexts;

        std::queue<uint64_t> m_pendingRequests;
        void ProcessPendingRequests_();


        // ======== 上游链接相关（如gem5）========
        Ptr<ubsim::UbsimMemDev> m_upperDev;
        bool m_useUbsimUpperDev = false;
        bool InitializeUbsimUpperDev_();

        // 上游来的请求中 req_id 可能来自不同的主机且req_id相同，因此需要为每一个请求赋予一个唯一的ID

        static std::atomic<uint32_t> m_taskId;

        struct RequestInfo
        {
            UbMemOperationType op_type = UbMemOperationType::STORE;
            uint64_t req_id = 0;
            uint64_t addr = 0;
            uint16_t len  = 0;
            uint32_t src = 0;
            uint32_t dst = 0;
            bool posted = false;
        };
        struct PendingHostResponse
        {
            RequestInfo reqInfo;
            Ptr<Packet> readData;
        };
        // 任务唯一ID和请求信息映射表
        std::unordered_map<uint64_t, RequestInfo> m_taskIdForRequest;
        std::queue<PendingHostResponse> m_pendingHostResponses;


        // 生成本地内存请求的报文
        Ptr<Packet> GenLocalPacket(uint32_t src, uint32_t dest, uint32_t size, uint64_t address, uint32_t taskId,
                            UbMemOperationType type, uint32_t threadId);

        // 处理内存语义任务完成的逻辑，该逻辑中会向GEM5回发报文
        void HandleTaskCompletion(uint32_t taskId);
        void CompleteTask(uint32_t taskId, Ptr<Packet> readData);
        bool SendHostResponse_(const RequestInfo& reqInfo, Ptr<Packet> readData);
        void RetryPendingHostResponses_();

        // 处理本地内存语义任务完成的逻辑，该逻辑为本地ramulator访问，不会产生网络请求
        void HandleLocalTaskCompletion(Ptr<Packet> packet);

    };
}

#endif
