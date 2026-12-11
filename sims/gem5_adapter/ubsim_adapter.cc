/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include <algorithm>
#include <csignal>
#include <sstream>
#include <thread>

#include <adapter/logging/logger.h>

#include "base/logging.hh"
#include "debug/UbsimAdapter.hh"
#include "sim/sim_exit.hh"
#include "ubsim/ubsim_adapter.hh"

namespace gem5 {
namespace memory {

/**
 * @brief 构造UBSIM适配器
 *
 * @param p 来自gem5配置系统的参数结构
 *
 * 初始化基类AbstractMemory，并设置CPU侧端口、同步事件和响应发送事件。
 * 特别需要指定memory命名空间以正确调用基类构造函数。
 */
UbsimAdapter::UbsimAdapter(const UbsimAdapterParams& p)
    : memory::AbstractMemory(p),
      portName(p.port_name),
      enableLoopback(p.enable_loopback),
      yieldOnRequest(p.yield_on_request),
      sourceId(p.source_id),
      defaultTargetId(p.default_target_id),
      remoteRouteBase(p.remote_route_base),
      remoteRouteSize(p.remote_route_size),
      remoteRouteTargetId(p.remote_route_target_id),
      remoteRoutePageSize(p.remote_route_page_size),
      remoteRouteTargetCount(p.remote_route_target_count),
      remoteRoutePageCount(p.remote_route_page_count),
      remotePayloadBase(p.remote_payload_base),
      remotePayloadSize(p.remote_payload_size),
      recvWaitBase(p.recv_wait_base),
      recvWaitSize(p.recv_wait_size),
      cpuSidePort(name() + ".cpu_side", this),
      syncEvent([this] { processSyncAndReceive(); }, name() + ".sync_event"),
      // 重试和响应队列机制
      retryResp(false),
      sendResponseEvent([this] { sendResponse(); }, name() + ".resp_event"),
      // 初始化自增ID生成器
      uniqueIdGenerator(1),
      sentinel(std::make_shared<int>(0)),
      outDir(p.outdir)
{
    std::stringstream routeTable(p.remote_route_target_table);
    std::string target;
    while (std::getline(routeTable, target, ',')) {
        if (target.empty()) {
            continue;
        }
        try {
            remoteRouteTargetTable.push_back(std::stoull(target, nullptr, 0));
        } catch (...) {
            fatal("invalid remote route target table entry: %s", target);
        }
    }
    // 输出 m5out 目录信息到日志
    ubsim::LogStatsInfo("gem5", "m5out dir: {}", outDir);

    std::weak_ptr<int> weakSentinel = sentinel;

    gem5::registerExitCallback([this, weakSentinel]() {
        ubsim::LogStatsCompleted("gem5");
        // 检查对象是否还活着
        if (auto lock = weakSentinel.lock()) {
            this->sendTerminal();
        } else {
            // 对象已经析构，析构函数中已经发送终止消息，weak_ptr 无法锁定成 shared_ptr，安全跳过
        }
    });
}

bool UbsimAdapter::inRange(uint64_t addr, uint64_t len, uint64_t base, uint64_t size) const
{
    if (size == 0) {
        return false;
    }
    const uint64_t end = addr + len;
    const uint64_t rangeEnd = base + size;
    if (end < addr || rangeEnd < base) {
        return false;
    }
    return addr >= base && end <= rangeEnd;
}

uint64_t UbsimAdapter::targetIdFor(uint64_t addr, uint64_t len) const
{
    if (inRange(addr, len, remoteRouteBase, remoteRouteSize)) {
        if (remoteRoutePageSize != 0) {
            const uint64_t page = (addr - remoteRouteBase) / remoteRoutePageSize;
            if (remoteRoutePageCount != 0 && page >= remoteRoutePageCount) {
                fatal("UBSIM route page out of range: page=%llu page_count=%llu",
                      page, remoteRoutePageCount);
            }
            if (!remoteRouteTargetTable.empty()) {
                if (page >= remoteRouteTargetTable.size()) {
                    fatal("UBSIM route table miss: page=%llu table_size=%zu",
                          page, remoteRouteTargetTable.size());
                }
                return remoteRouteTargetTable[page];
            }
            if (remoteRouteTargetCount != 0) {
                return page % remoteRouteTargetCount;
            }
        }
        return remoteRouteTargetId;
    }
    return defaultTargetId;
}

void UbsimAdapter::validateRouteConfig() const
{
    if (remoteRouteSize == 0 || remoteRoutePageSize == 0) {
        return;
    }
    if (remoteRoutePageSize < 0x1000ULL || (remoteRoutePageSize & 0xfffULL) != 0) {
        fatal("UBSIM route stride must be a 4KiB multiple: stride=%llu",
              remoteRoutePageSize);
    }
    if ((remoteRouteBase & 0xfffULL) != 0 ||
        (remoteRouteSize % remoteRoutePageSize) != 0) {
        fatal("UBSIM route mapping is not page aligned: base=%#llx size=%#llx stride=%#llx",
              remoteRouteBase, remoteRouteSize, remoteRoutePageSize);
    }
    const uint64_t derivedPages = remoteRouteSize / remoteRoutePageSize;
    if (remoteRoutePageCount != 0 && remoteRoutePageCount != derivedPages) {
        fatal("UBSIM mapping capacity mismatch: configured_pages=%llu derived_pages=%llu",
              remoteRoutePageCount, derivedPages);
    }
    if (!remoteRouteTargetTable.empty() &&
        remoteRouteTargetTable.size() != derivedPages) {
        fatal("UBSIM route table size mismatch: table=%zu required=%llu",
              remoteRouteTargetTable.size(), derivedPages);
    }
    if (remoteRouteTargetCount != 0) {
        for (const auto target : remoteRouteTargetTable) {
            if (target >= remoteRouteTargetCount) {
                fatal("UBSIM route target out of range: target=%llu count=%llu",
                      target, remoteRouteTargetCount);
            }
        }
    }
}

bool UbsimAdapter::shouldUseRemotePayload(uint64_t addr, uint64_t len) const
{
    return inRange(addr, len, remotePayloadBase, remotePayloadSize);
}

bool UbsimAdapter::isRecvWaitRequest(uint64_t addr, uint64_t len) const
{
    return inRange(addr, len, recvWaitBase, recvWaitSize);
}

bool UbsimAdapter::isRemoteMailboxEventWrite(uint64_t addr, uint64_t len) const
{
    if (!inRange(addr, len, remoteRouteBase, remoteRouteSize) || len > sizeof(uint64_t)) {
        return false;
    }
    const uint64_t pageSize = remoteRoutePageSize != 0 ? remoteRoutePageSize : 0x1000ULL;
    const uint64_t slotOffset = (addr - remoteRouteBase) % pageSize;
    return slotOffset == 0 || slotOffset == 0x800ULL;
}

void UbsimAdapter::sendTerminal()
{
    // 不断尝试直到结束消息发送出去
    while (!ubsimPort.terminate()) {
    }
}

UbsimAdapter::~UbsimAdapter()
{
    // 析构也应该尝试发送结束信号
    sendTerminal();
}

/**
 * @brief 按名称获取端口用于连接
 *
 * @param if_name 接口端口的名称
 * @param idx 端口索引
 * @return 所请求端口的引用
 *
 * 支持获取cpu_side端口，其他端口回退给基类处理。
 */
Port& UbsimAdapter::getPort(const std::string& if_name, PortID idx)
{
    if (if_name == "cpu_side") {
        return cpuSidePort;
    }
    // 回退给基类处理
    return memory::AbstractMemory::getPort(if_name, idx);
}

/**
 * @brief 初始化适配器
 *
 * 执行以下操作：
 * - 调用基类的init方法
 * - 发送地址范围变更通知
 * - 加载UBSIM端口配置（非回环模式）
 * - 初始化UBSIM MemPort
 */
void UbsimAdapter::init()
{
    memory::AbstractMemory::init();

    validateRouteConfig();

    if (cpuSidePort.isConnected()) {
        cpuSidePort.sendRangeChange();
    }

    if (enableLoopback) {
        DPRINTF(UbsimAdapter, "UbsimAdapter [%s] is running in LOOPBACK (Mock) MODE. ZMQ is disconnected.", portName);
        return;
    }

    ubsim::PortParams params;
    ubsim::PortParamsLoader loader;

    if (!loader.loadFromEnv(portName, &params)) {
        fatal("UBSIM_PORTS not found or parse failed: %s", portName);
    }

    if (!ubsimPort.init(params)) {
        fatal("UBSIM MemPort init failed: %s", portName);
    }

    // 根据同步模式设置sync标志和轮询间隔
    if (params.channel.syncMode == ubsim::SyncMode::kRequired) {
        sync = 1;
    } else {
        sync = 0;
    }
    pollInterval = params.channel.syncInterval;
}

/**
 * @brief 启动仿真
 *
 * 在非回环模式下，调度首次同步事件以启动UBSIM通信。
 */
void UbsimAdapter::startup()
{
    if (!enableLoopback) {
        schedule(syncEvent, curTick());
    }
}

/**
 * @brief 时序模式的请求接收
 *
 * @param pkt 输入的请求数据包
 * @return true表示请求被接受
 *
 * 将请求转发给UBSIM处理。
 */
bool UbsimAdapter::CpuSidePort::recvTimingReq(PacketPtr pkt)
{
    if (pkt == nullptr) {
        return false;
    }
    DPRINTF(UbsimAdapter, "recvTimingReq: %s addr %#x size %d need response %d\n", pkt->cmdString(), pkt->getAddr(),
            pkt->getSize(), pkt->needsResponse());
    return owner->sendToUbsim(pkt);
}

/**
 * @brief 处理CPU侧端口的响应重试
 *
 * 当CPU侧端口响应传输失败时，清除重试标志并尝试重新发送响应。
 */
void UbsimAdapter::recvRespRetry()
{
    retryResp = false;
    sendResponse();
}

/**
 * @brief 发送响应
 *
 * 从响应队列取出一个数据包发送到CPU侧端口。
 * 如果发送失败，设置重试标志等待下次重试。
 * 如果发送成功且队列非空，调度下一次发送。
 */
void UbsimAdapter::sendResponse()
{
    if (retryResp || responseQueue.empty()) {
        return;
    }

    bool success = cpuSidePort.sendTimingResp(responseQueue.front());
    if (success) {
        responseQueue.pop_front();
        if (!responseQueue.empty() && !sendResponseEvent.scheduled()) {
            schedule(sendResponseEvent, curTick());
        }
    } else {
        retryResp = true;
    }
}

/**
 * @brief 访问数据包内容并入队响应
 *
 * @param pkt 要处理的数据包
 *
 * 执行内存访问，如果需要响应则将数据包转换为响应包，
 * 并根据延迟时间调度响应发送事件。对于不需要响应的请求
 * 直接删除以防止内存泄漏。
 */
void UbsimAdapter::accessAndEnqueueResponse(PacketPtr pkt)
{
    // access后，needsResponse会变，所以这里一定要提前获取
    bool needsResponse = pkt->needsResponse();
    access(pkt);
    if (needsResponse) {
        if (!pkt->isResponse()) {
            pkt->makeResponse();
        }
        Tick time = curTick() + pkt->headerDelay + pkt->payloadDelay;
        pkt->headerDelay = pkt->payloadDelay = 0;
        responseQueue.push_back(pkt);

        if (!retryResp && !sendResponseEvent.scheduled()) {
            schedule(sendResponseEvent, time);
        }
    } else {
        // 对于不需要响应的请求直接清理，防止内存泄漏
        delete pkt;
    }
}

void UbsimAdapter::enqueueResponseWithoutAccess(PacketPtr pkt, bool forceResponse)
{
    const bool needsResponse = forceResponse || pkt->needsResponse();
    if (needsResponse) {
        if (!pkt->isResponse()) {
            pkt->makeResponse();
        }
        Tick time = curTick() + pkt->headerDelay + pkt->payloadDelay;
        pkt->headerDelay = pkt->payloadDelay = 0;
        responseQueue.push_back(pkt);

        if (!retryResp && !sendResponseEvent.scheduled()) {
            schedule(sendResponseEvent, time);
        }
    } else {
        delete pkt;
    }
}

void UbsimAdapter::releaseRecvWait(uint64_t delayTicks)
{
    if (pendingRecvWaitPkt == nullptr) {
        return;
    }

    PacketPtr pkt = pendingRecvWaitPkt;
    pendingRecvWaitPkt = nullptr;
    pkt->headerDelay += std::max<uint64_t>(1, delayTicks);
    enqueueResponseWithoutAccess(pkt);
}

/**
 * @brief 发送数据包到UBSIM
 *
 * @param pkt 要发送的数据包
 * @return true表示数据包被接受，false表示缓冲区已满或发送失败
 */
bool UbsimAdapter::sendToUbsim(PacketPtr pkt)
{
    if (enableLoopback) {
        accessAndEnqueueResponse(pkt);
        return true;
    }

    const bool is_read = pkt->isRead();
    const bool is_write = pkt->isWrite();
    // AbstractMemory::access() converts response-bearing writes into response
    // packets. Preserve the request-side property before that conversion so
    // an uncacheable posted store still receives its CPU-side completion.
    const bool writeNeedsResponse = is_write && pkt->needsResponse();
    if (!is_read && !is_write) {
        accessAndEnqueueResponse(pkt);
        return true;
    }

    if (is_read && isRecvWaitRequest(pkt->getAddr(), pkt->getSize())) {
        if (!yieldOnRequest) {
            accessAndEnqueueResponse(pkt);
            return true;
        }
        if (pendingRecvWaitPkt != nullptr) {
            fatal("Nested explicit recv wait is not supported");
        }
        pendingRecvWaitPkt = pkt;
        // This wait can be issued in the same tick as another UBSIM request
        // exit.  Make the receive-wait boundary win that event-order race;
        // otherwise GM observes the older cause and never releases the
        // pending wait packet.
        exitSimLoopNow("ubsim recv wait");
        return true;
    }

    if (is_write && isRecvWaitRequest(pkt->getAddr(), pkt->getSize())) {
        enqueueResponseWithoutAccess(pkt);
        if (yieldOnRequest) {
            exitSimLoop("ubsim send wait", 0, curTick());
        }
        return true;
    }

    if (yieldOnRequest && is_write &&
        inRange(pkt->getAddr(), pkt->getSize(), remoteRouteBase, remoteRouteSize) &&
        targetIdFor(pkt->getAddr(), pkt->getSize()) == sourceId) {
        accessAndEnqueueResponse(pkt);
        return true;
    }

    uint64_t currentTs = curTick();
    auto* msg = ubsimPort.allocate_send_buffer(currentTs);
    if (msg == nullptr)
        return false;

    // 使用原子自增ID生成器获取唯一ID
    uint64_t uniqueId = uniqueIdGenerator.fetch_add(1);

    msg->requestId = uniqueId;
    msg->address = pkt->getAddr();
    msg->lengthBytes = pkt->getSize();
    msg->sourceId = sourceId;
    msg->targetId = targetIdFor(msg->address, msg->lengthBytes);

    if (pkt->isRead()) {
        msg->setType(ubsim::MemMessageType::kReadReq);
    } else if (pkt->isWrite()) {
        msg->setType(inRange(msg->address, msg->lengthBytes, remoteRouteBase, remoteRouteSize)
                         ? ubsim::MemMessageType::kWritePosted
                         : ubsim::MemMessageType::kWriteReq);
        if (msg->lengthBytes <= ubsimPort.maxMessageBytes()) {
            pkt->writeData(msg->payload);
            access(pkt);
        } else {
            fatal("Payload exceeds UBSIM max bytes!");
        }
    } else {
        return true;
    }

    if (!ubsimPort.send(msg)) {
        return false;
    }

    if (is_write) {
        enqueueResponseWithoutAccess(pkt, writeNeedsResponse);
        return true;
    }

    pendingRequests[uniqueId] = pkt;

    if (yieldOnRequest) {
        exitSimLoop("ubsim request issued", 0, curTick());
    }

    return true;
}

/**
 * @brief 处理单个UBSIM响应消息
 *
 * @param msg 从UBSIM接收到的消息
 *
 * 将响应消息转换为gem5 Packet，并加入响应队列。
 * 如果找不到对应的请求，记录警告日志。
 */
void UbsimAdapter::handleUbsimResponse(ubsim::MemMessage* msg)
{
    auto it = pendingRequests.find(msg->requestId);
    if (it != pendingRequests.end()) {
        PacketPtr respPkt = it->second;
        // 删除pendingRequests中对应的报文
        pendingRequests.erase(it);

        const bool useRemotePayload = msg->getType() == ubsim::MemMessageType::kReadResp &&
                                      msg->hasPayload() &&
                                      shouldUseRemotePayload(respPkt->getAddr(), respPkt->getSize());
        if (useRemotePayload) {
            respPkt->setData(msg->payload);
            enqueueResponseWithoutAccess(respPkt);
            return;
        }

        // 放入响应队列，准备回给CPU
        accessAndEnqueueResponse(respPkt);
    } else {
        DPRINTF(UbsimAdapter, "Received UBSIM response for unknown requestId: %llu", msg->requestId);
    }
}

/**
 * @brief 从UBSIM接收并处理所有可用消息
 *
 * @param currentTs 当前仿真时间戳
 *
 * 循环从UBSIM端口接收消息，直到管道为空。
 * 忽略同步消息，处理读写响应消息。
 */
void UbsimAdapter::receivePendingMessages(uint64_t currentTs)
{
    // 只要在循环里，就不断拉取ZMQ管道里的消息
    while (true) {
        ubsim::ReceiveStatus status = ubsim::ReceiveStatus::kEmpty;
        auto* msg = ubsimPort.receive(currentTs, &status);

        if (msg == nullptr || status == ubsim::ReceiveStatus::kEmpty ||
            status == ubsim::ReceiveStatus::kPendingFuture) {
            // 当前管道已空，跳出内部收包循环
            break;
        }
        if (msg->isSync()) {
            // 忽略纯Sync消息
            continue;
        }

        // 处理读写响应包
        if (msg->getType() == ubsim::MemMessageType::kReadResp || msg->getType() == ubsim::MemMessageType::kWriteResp) {
            handleUbsimResponse(msg);
        }
    }
}

/**
 * @brief 处理报文，等待UBSIM时间推进
 *
 * @param currentTs 当前仿真时间戳
 * @return 推进后的安全时间戳
 *
 * 循环等待UBSIM时间推进，如果时间未推进则让出CPU时间片。
 * 在等待期间持续接收消息以避免死锁。
 */
uint64_t UbsimAdapter::waitForUbsimAdvance(uint64_t currentTs)
{
    // 非同步模式：接收消息后直接按轮询间隔推进时间
    if (sync == 0) {
        receivePendingMessages(currentTs);
        return currentTs + pollInterval;
    }

    uint64_t safeTs = currentTs;

    // 同步模式：只要远端时间没越过当前时间，就一直留在这里"边等边收包"
    do {
        // 接收管道中的消息
        receivePendingMessages(currentTs);

        // 更新安全时间
        safeTs = ubsimPort.safeTimestamp(currentTs);
        // 如果时间仍未推进，让出CPU时间片，防止单核100%占用
        if (safeTs <= currentTs) {
            std::this_thread::yield();
        }
    } while (safeTs <= currentTs);

    return safeTs;
}

/**
 * @brief 处理同步并接收待处理消息
 *
 * 该方法执行以下操作：
 * 1. 向UBSIM发送同步心跳
 * 2. 等待UBSIM时间推进，同时接收所有可用消息
 * 3. 调度下一次同步事件
 */
void UbsimAdapter::processSyncAndReceive()
{
    uint64_t currentTs = curTick();
    // 发出同步心跳
    while (!ubsimPort.emitSync(currentTs)) {
    }

    // 等待UBSIM时间推进，并在等待期间接收消息
    uint64_t safeTs = waitForUbsimAdvance(currentTs);

    // 此时safeTs必然严格大于currentTs，调度下一次事件
    schedule(syncEvent, safeTs);
}

/**
 * @brief 构造原子模式请求消息
 *
 * @param pkt 输入的数据包
 * @param currentTs 当前时间戳
 * @return 构造的消息指针，失败返回nullptr
 *
 * 将gem5数据包转换为UBSIM消息格式，包括设置地址、数据、请求类型等。
 */
ubsim::MemMessage* UbsimAdapter::CpuSidePort::buildAtomicMessage(PacketPtr pkt, uint64_t currentTs)
{
    auto* msg = owner->ubsimPort.allocate_send_buffer(currentTs);
    if (msg == nullptr) {
        return nullptr;
    }

    uint64_t uniqueId = owner->uniqueIdGenerator.fetch_add(1);
    msg->requestId = uniqueId;
    msg->address = pkt->getAddr();
    msg->lengthBytes = pkt->getSize();
    msg->sourceId = owner->sourceId;
    msg->targetId = owner->targetIdFor(msg->address, msg->lengthBytes);

    if (pkt->isRead()) {
        msg->setType(ubsim::MemMessageType::kReadReq);
    } else {
        msg->setType(owner->inRange(msg->address, msg->lengthBytes, owner->remoteRouteBase, owner->remoteRouteSize)
                         ? ubsim::MemMessageType::kWritePosted
                         : ubsim::MemMessageType::kWriteReq);
        if (msg->lengthBytes <= owner->ubsimPort.maxMessageBytes()) {
            pkt->writeData(msg->payload);
        } else {
            fatal("Payload exceeds UBSIM max bytes!");
        }
    }

    return msg;
}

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
Tick UbsimAdapter::CpuSidePort::waitAtomicResponse(uint64_t uniqueId, uint64_t currentTs)
{
    const Tick pollTime = 0;
    Tick simulatedLatency = pollTime;
    bool responseReceived = false;

    while (!responseReceived) {
        ubsim::ReceiveStatus status = ubsim::ReceiveStatus::kEmpty;
        auto* resp = owner->ubsimPort.receive(pollTime, &status);

        if (resp != nullptr) {
            if (resp->isSync()) {
                continue;
            }

            if (resp->requestId != uniqueId) {
                DPRINTF(UbsimAdapter, "Atomic mode received unexpected response ID: %llu\n", resp->requestId);
                continue;
            }

            if (resp->header.timestamp > currentTs) {
                simulatedLatency = resp->header.timestamp - currentTs;
            }
            responseReceived = true;
        } else {
            std::this_thread::yield();
        }
    }

    return simulatedLatency;
}

/**
 * @brief 原子模式访问回调
 *
 * @param pkt 输入的数据包
 * @return Tick类型，返回访问延迟估算值
 */
Tick UbsimAdapter::CpuSidePort::recvAtomic(PacketPtr pkt)
{
    DPRINTF(UbsimAdapter, "recvAtomicReq: %s addr %#x size %d need response %d\n", pkt->cmdString(), pkt->getAddr(),
            pkt->getSize(), pkt->needsResponse());
    // 原子模式下，默认要求全局使用no sync模式（需要在配置文件中体现），因为atomic模式不关心具体时延，着重于功能验证。
    // 由于原子模式下仿真时间是暂停的，时间无法往前推进（无法触发sync），需要等待recvAtomic返回时延
    const Tick pollTime = 0;

    // 1. 影子内存机制：直接读写 gem5 本地的 Backing Store，确保功能正确
    owner->access(pkt);

    // 如果是回环模式或非读写请求，直接返回固定延迟
    if (owner->enableLoopback || (!pkt->isRead() && !pkt->isWrite())) {
        return pollTime;
    }

    // 2. 将请求发往 UBSim
    uint64_t currentTs = curTick();
    auto* msg = buildAtomicMessage(pkt, currentTs);
    if (msg == nullptr) {
        return pollTime;
    }

    uint64_t uniqueId = msg->requestId;
    if (!owner->ubsimPort.send(msg)) {
        return pollTime;
    }

    // 3. 同步阻塞等待响应
    return waitAtomicResponse(uniqueId, currentTs);
}

/**
 * @brief 函数式访问回调
 *
 * @param pkt 要访问的数据包
 *
 * 直接调用owner的access方法进行内存访问。
 */
void UbsimAdapter::CpuSidePort::recvFunctional(PacketPtr pkt)
{
    owner->access(pkt);
}

/**
 * @brief 响应重试回调
 *
 * 当CPU侧端口响应传输失败时，调用owner的处理逻辑。
 */
void UbsimAdapter::CpuSidePort::recvRespRetry()
{
    owner->recvRespRetry();
}

/**
 * @brief 查询可用地址范围
 *
 * @return AddrRangeList类型，返回此端口响应的地址范围列表
 *
 * 获取所属UbsimAdapter实例的地址范围，用于gem5查询内存可响应的地址区间。
 */
AddrRangeList UbsimAdapter::CpuSidePort::getAddrRanges() const
{
    AddrRangeList ranges;
    ranges.push_back(owner->getAddrRange());
    return ranges;
}

void UbsimAdapter::sendUnmapReq(Addr vaddr, uint64_t size)
{
    if (enableLoopback) return;

    uint64_t currentTs = curTick();
    auto* msg = ubsimPort.allocate_send_buffer(currentTs);
    if (msg == nullptr) return;

    // 填充报文，类型设置为 kFreeReq
    msg->requestId = uniqueIdGenerator.fetch_add(1);
    msg->address = vaddr;
    msg->lengthBytes = size;
    msg->sourceId = 0; // 根据你的配置设置
    msg->setType(ubsim::MemMessageType::kFreeReq);

    if (!ubsimPort.send(msg)) {
        DPRINTF(UbsimAdapter, "Failed to send Unmap (Free) request to UBSIM\n");
    } else {
        DPRINTF(UbsimAdapter, "Forwarded munmap to UBSIM: addr %#x, size %llu\n", vaddr, size);
    }
}

/**
 * @brief 发送Mmap请求到UBSIM
 *
 * @param vaddr 虚拟地址
 * @param size 申请的内存大小
 *
 * 发送一个malloc类型的请求到UBSIM，用于申请内存。
 * 在回环模式下直接返回，不发送任何消息。
 */
void UbsimAdapter::sendMmapReq(Addr vaddr, uint64_t size)
{
    if (enableLoopback) return;

    uint64_t currentTs = curTick();
    auto* msg = ubsimPort.allocate_send_buffer(currentTs);
    if (msg == nullptr) return;

    // 填充报文，类型设置为 kMallocReq
    msg->requestId = uniqueIdGenerator.fetch_add(1);
    msg->address = vaddr;
    msg->lengthBytes = size;
    msg->sourceId = 0; // 根据你的配置设置
    msg->targetId = 1;
    msg->setType(ubsim::MemMessageType::kMallocReq);

    if (!ubsimPort.send(msg)) {
        DPRINTF(UbsimAdapter, "Failed to send Mmap (Malloc) request to UBSIM\n");
    } else {
        DPRINTF(UbsimAdapter, "Forwarded mmap to UBSIM: addr %#x, size %llu\n", vaddr, size);
    }
}

}  // namespace memory
}  // namespace gem5
