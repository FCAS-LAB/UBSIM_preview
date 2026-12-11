/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#ifndef __MEM_UBSIM_ADAPTER_HH__
#define __MEM_UBSIM_ADAPTER_HH__

#include <atomic>
#include <deque>
#include <string>
#include <unordered_map>
#include <memory>
#include <vector>

#include "mem/abstract_mem.hh"
#include "mem/port.hh"
#include "params/UbsimAdapter.hh"
#include "sim/eventq.hh"
#include "base/callback.hh"

#include <adapter/port/memory_port.h>
#include <adapter/utils/port_params_loader.h>

namespace gem5 {

namespace memory {

/**
 * @brief gem5内存子系统的UBSIM适配器
 *
 * @details
 * 该类负责桥接gem5与UBSIM内存仿真模块，主要功能包括：
 * - 通过环境配置初始化UBSIM MemPort
 * - 将gem5的Packet请求转换为UBSIM消息
 * - 同步gem5与UBSIM仿真之间的时间
 * - 将响应消息回CPU侧端口
 *
 * 适配器支持两种工作模式：
 * - 普通模式：通过ZeroMQ与UBSIM完整集成
 * - 回环模式：用于测试的模拟模式，无需UBSIM连接
 */
class UbsimAdapter : public AbstractMemory {
public:
    /**
     * @brief 使用给定参数构造UBSIM适配器
     * @param p 来自gem5配置系统的参数结构
     */
    explicit UbsimAdapter(const UbsimAdapterParams &p);

    virtual ~UbsimAdapter();

    void sendTerminal();

    /**
     * @brief 构造后初始化适配器
     *
     * 设置端口连接，并在非回环模式下初始化UBSIM MemPort
     */
    void init() override;

    /**
     * @brief 启动仿真并调度同步事件
     */
    void startup() override;

    /**
     * @brief 按名称获取端口用于连接
     * @param if_name 接口端口的名称
     * @param idx 端口索引（默认值：InvalidPortID）
     * @return 所请求端口的引用
     */
    Port &getPort(const std::string &if_name, PortID idx = InvalidPortID) override;

    /**
     * @brief 发送数据包到UBSIM进行处理
     * @param pkt 要发送的数据包
     * @return true表示数据包被接受，false表示缓冲区已满
     */
    bool sendToUbsim(PacketPtr pkt);

    /** Send an accepted posted write once the UBSIM ring has space. */
    void drainPendingPostedWrite();

    /**
     * @brief 处理CPU侧端口的响应重试
     */
    void recvRespRetry();

    void sendUnmapReq(Addr vaddr, uint64_t size);

    /**
     * @brief 发送Mmap请求到UBSIM
     * @param vaddr 虚拟地址
     * @param size 申请的内存大小
     */
    void sendMmapReq(Addr vaddr, uint64_t size);

    void releaseRecvWait(uint64_t delayTicks);

protected:
    /**
     * @brief 处理单个UBSIM响应消息
     *
     * @param msg 从UBSIM接收到的消息
     *
     * 将响应消息转换为gem5 Packet，并加入响应队列。
     * 如果找不到对应的请求，记录警告日志。
     */
    void handleUbsimResponse(ubsim::MemMessage* msg);

    /**
     * @brief 从UBSIM接收并处理所有可用消息
     *
     * @param currentTs 当前仿真时间戳
     *
     * 循环从UBSIM端口接收消息，直到管道为空。
     * 忽略同步消息，处理读写响应消息。
     */
    void receivePendingMessages(uint64_t currentTs);

    /**
     * @brief 等待UBSIM时间推进
     *
     * @param currentTs 当前仿真时间戳
     * @return 推进后的安全时间戳
     *
     * 循环等待UBSIM时间推进，如果时间未推进则让出CPU时间片。
     * 在等待期间持续接收消息以避免死锁。
     */
    uint64_t waitForUbsimAdvance(uint64_t currentTs);

    /** 定期同步和接收处理的事件 */
    EventFunctionWrapper syncEvent;

    /**
     * @brief 向CPU发送单个响应数据包
     *
     * 处理端口拥塞时的重试逻辑
     */
    void sendResponse();

    /**
     * @brief 访问数据包内容并入队响应
     *
     * @param pkt 要处理的数据包
     *
     * 执行内存访问，必要时将数据包转换为响应，
     * 并入队以便延迟发送给CPU
     */
    void accessAndEnqueueResponse(PacketPtr pkt);

    /** 待处理请求的映射表，以唯一请求ID为索引 */
    std::unordered_map<uint64_t, PacketPtr> pendingRequests;

    /** 原子操作的自增请求ID生成器，作为request唯一标识 */
    std::atomic<uint64_t> uniqueIdGenerator;

private:
    /** UBSIM内存端口，用于消息通信 */
    ubsim::MemPort ubsimPort;

    /** 端口名称，用于环境配置查找 */
    std::string portName;

    /** 退出回调，用于在 gem5 侧退出时发送结束消息 */
    bool isTerminated = false;

    /** 一个空的指针，用它来追踪此对象的生命周期 */
    std::shared_ptr<int> sentinel;

    /** gem5 输出目录，用于日志输出 */
    std::string outDir;

    /**
     * @brief 用于测试的回环模式开关
     *
     * 启用后，适配器以模拟模式运行，不连接实际UBSIM模块
     */
    bool enableLoopback;

    /** GM/GW 模式下，发出 UBSIM 请求后立即返回控制循环。 */
    bool yieldOnRequest;

    /** UBSIM 消息中的 source id，仅用于下游日志和端到端标识。 */
    uint64_t sourceId;

    /** 普通内存访问默认路由目标。 */
    uint64_t defaultTargetId;

    /** 显式远端路由窗口，通常用于 shared mailbox。 */
    uint64_t remoteRouteBase;
    uint64_t remoteRouteSize;
    uint64_t remoteRouteTargetId;
    /** Optional page-addressed target selection for all-to-all mailboxes. */
    uint64_t remoteRoutePageSize;
    uint64_t remoteRouteTargetCount;
    uint64_t remoteRoutePageCount;
    std::vector<uint64_t> remoteRouteTargetTable;

    /** 读响应是否接受远端 payload 的窗口，非该窗口继续使用 gem5 本地 backing store。 */
    uint64_t remotePayloadBase;
    uint64_t remotePayloadSize;
    uint64_t recvWaitBase;
    uint64_t recvWaitSize;

    bool inRange(uint64_t addr, uint64_t len, uint64_t base, uint64_t size) const;
    uint64_t targetIdFor(uint64_t addr, uint64_t len) const;
    bool shouldUseRemotePayload(uint64_t addr, uint64_t len) const;
    bool isRecvWaitRequest(uint64_t addr, uint64_t len) const;
    bool isRemoteMailboxEventWrite(uint64_t addr, uint64_t len) const;
    void validateRouteConfig() const;
    void enqueueResponseWithoutAccess(PacketPtr pkt, bool forceResponse = false);

    /** 同步模式标志：1=强同步模式（kRequired），0=非同步模式（kDisabled） */
    int sync = 1;

    /** 非同步模式下的轮询间隔（ps），用于时间推进计算 */
    uint64_t pollInterval = 10 * 1000;

    /**
     * @brief CPU侧端口，用于接收来自CPU的请求
     *
     * 该嵌套端口类处理与CPU侧系统的gem5时序协议通信
     */
    class CpuSidePort : public ResponsePort {
    public:
        CpuSidePort(const std::string& name, UbsimAdapter* owner)
            : ResponsePort(name), owner(owner) {}

        /**
         * @brief 原子访问回调
         * @param pkt 输入的数据包
         * @return 始终返回0
         */
        Tick recvAtomic(PacketPtr pkt) override;

        /**
         * @brief 用于调试/仿真控制的函数式访问
         * @param pkt 要访问的数据包
         */
        void recvFunctional(PacketPtr pkt) override;

        /**
         * @brief 时序模式的请求接收
         * @param pkt 输入的请求数据包
         * @return true表示请求被接受，false表示拒绝
         */
        bool recvTimingReq(PacketPtr pkt) override;

        /**
         * @brief 响应传输失败时的重试回调
         */
        void recvRespRetry() override;

        /**
         * @brief 查询可用地址范围
         * @return 此端口响应的地址范围列表
         */
        AddrRangeList getAddrRanges() const override;

    private:
        /** 指向所属UbsimAdapter实例的指针 */
        UbsimAdapter* owner;

        /**
         * @brief 构造原子模式请求消息
         *
         * @param pkt 输入的数据包
         * @param currentTs 当前时间戳
         * @return 构造的消息指针，失败返回nullptr
         *
         * 将gem5数据包转换为UBSIM消息格式，包括设置地址、数据、请求类型等。
         */
        ubsim::MemMessage* buildAtomicMessage(PacketPtr pkt, uint64_t currentTs);

        /**
         * @brief 原子模式同步等待响应
         *
         * @param uniqueId 请求的唯一标识
         * @param currentTs 发起请求时的时间戳
         * @return Tick类型，计算得到的模拟延迟
         *
         * 阻塞等待UBSIM响应，返回根据响应时间戳计算的实际延迟。
         * 循环拉取ZMQ管道消息，直到收到对应响应或发现时序混乱。
         */
        Tick waitAtomicResponse(uint64_t uniqueId, uint64_t currentTs);
    };

    /** CPU侧端口实例 */
    CpuSidePort cpuSidePort;

    /** 待发送响应的队列 */
    std::deque<PacketPtr> responseQueue;

    /** 标记响应传输是否需要重试 */
    bool retryResp;

    /** CPU request rejected because the UBSIM send buffer was full. */
    bool retryReq = false;

    /** CPU request accepted while waiting for a UBSIM send slot. */
    PacketPtr pendingPostedWritePkt = nullptr;

    /** 延迟响应发送的事件 */
    EventFunctionWrapper sendResponseEvent;

    PacketPtr pendingRecvWaitPkt = nullptr;

    /**
     * @brief 处理同步并接收待处理消息
     *
     * 该方法执行以下操作：
     * 1. 向UBSIM发送同步心跳
     * 2. 等待UBSIM时间推进，同时接收所有可用消息
     * 3. 调度下一次同步事件
     */
    void processSyncAndReceive();
};

} // namespace memory
} // namespace gem5

#endif // __MEM_UBSIM_ADAPTER_HH__
