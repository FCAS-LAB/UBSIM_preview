/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include "ummu_decoder.h"

#include <algorithm>
#include <thread>

namespace ubsim {

// 静态成员初始化
std::atomic<uint64_t> UmmuDecoder::query_id_generator_(0);

/**
 * @brief 页大小常量（4KB）
 */
constexpr uint64_t PAGE_SIZE = 4096ULL;

/**
 * @brief 页掩码，用于地址对齐
 */
constexpr uint64_t PAGE_MASK = ~(PAGE_SIZE - 1);

/**
 * @brief 默认本地访问延迟（1ns）
 */
constexpr uint64_t DEFAULT_LOCAL_LATENCY_PS = 1000ULL;

/**
 * @brief 默认远端访问惩罚（5ns）
 */
constexpr uint64_t DEFAULT_REMOTE_LATENCY_PS = 5000ULL;

/**
 * @brief 最大等待迭代次数
 */
constexpr uint64_t MAX_WAIT_ITERATIONS = 10000ULL;

UmmuDecoder::UmmuDecoder(uint32_t node_id)
    : node_id_(node_id),
      initialized_(false),
      exit_flag_(false),
      last_timestamp_(0),
      local_access_latency_ps_(DEFAULT_LOCAL_LATENCY_PS),
      remote_access_latency_ps_(DEFAULT_REMOTE_LATENCY_PS)
{
}

bool UmmuDecoder::init(const std::string &gem5_port_name, const std::string &ga_port_name,
                       const std::string &ramulator_port_name, const std::string &ns3_port_name)
{
    if (initialized_) {
        ubsim::LogWarn("UmmuDecoder", "Node {}: Already initialized!", node_id_);
        return false;
    }

    // 注册并初始化所有端口处理器
    registerPort(PortType::kGem5, std::make_unique<Gem5PortHandler>(this, gem5_port_name));
    registerPort(PortType::kGA, std::make_unique<GAPortHandler>(this, ga_port_name));
    registerPort(PortType::kRamulator, std::make_unique<RamulatorPortHandler>(this, ramulator_port_name));
    registerPort(PortType::kNS3UB, std::make_unique<Ns3UbPortHandler>(this, ns3_port_name));

    // 初始化所有已注册的端口
    for (auto &pair : ports_) {
        if (pair.second) {
            pair.second->init();
        }
    }

    initialized_ = true;
    last_timestamp_ = 0;

    ubsim::LogInfo("UmmuDecoder", "Node {}: Initialized successfully with ports: Gem5={}, GA={}, Ramulator={}, NS3={}",
                   node_id_, gem5_port_name, ga_port_name, ramulator_port_name, ns3_port_name);
    return true;
}

bool UmmuDecoder::registerPort(PortType type, std::unique_ptr<PortHandler> handler)
{
    if (!handler) {
        ubsim::LogWarn("UmmuDecoder", "Node {}: Cannot register null port handler", node_id_);
        return false;
    }

    ports_[type] = std::move(handler);
    ubsim::LogInfo("UmmuDecoder", "Node {}: Registered port handler type={}", node_id_, static_cast<int>(type));
    return true;
}

void UmmuDecoder::pollAllPorts()
{
    // 先拉取所有消息
    for (auto &pair : ports_) {
        if (pair.second && pair.second->isInitialized()) {
            pair.second->poll(last_timestamp_);
        }
    }

    // 轮询完所有端口后，判断能否更新last_timestamp_
    // 逻辑：取所有端口最小的安全时间(min_timestamp)
    // 当last_timestamp_ >= min_timestamp则持续循环，直到min_timestamp > last_timestamp_
    uint64_t min_timestamp = UINT64_MAX;

    // 获取所有端口的最小安全时间
    for (auto &pair : ports_) {
        if (pair.second && pair.second->isInitialized()) {
            uint64_t port_safe_ts = pair.second->getPort().safeTimestamp(last_timestamp_);
            if (pair.first == PortType::kGA) {
                // 跳过GA的安全时间获取，因为GA强制no sync
                continue;
            }
            if (port_safe_ts < min_timestamp) {
                min_timestamp = port_safe_ts;
            }
        }
    }

    // 如果min_timestamp > last_timestamp_，可以推进时间
    if (min_timestamp > last_timestamp_) {
        last_timestamp_ = min_timestamp;
    }
}

bool UmmuDecoder::translate(MemMessage *original_msg, uint64_t vaddr, uint32_t *target_node_id, uint64_t *paddr,
                            uint64_t *size)
{
    // 1. 先查询本地缓存
    if (queryCache(vaddr, target_node_id, paddr, size)) {
        // 本地cache查询是否需要加上时延？
        ubsim::LogDebug("UmmuDecoder", "Node {}: Cache hit for vaddr=0x{:x}", node_id_, vaddr);
        return true;  // 缓存命中，同步返回成功
    }

    // 2. 缓存miss，发送查询请求到GA（异步查询）
    ubsim::LogInfo("UmmuDecoder", "Node {}: Cache miss for vaddr=0x{:x}, sending async query to GA", node_id_, vaddr);

    // 调用sendAddressQueryRequest，它会保存original_msg到pending_requests_中
    // 返回false表示需要异步等待GA响应
    return sendAddressQueryRequest(original_msg, vaddr);
}

bool UmmuDecoder::queryCache(uint64_t vaddr, uint32_t *target_node_id, uint64_t *paddr, uint64_t *size)
{
    uint64_t vaddr_key = vaddr & PAGE_MASK;  // 页对齐
    auto it = addr_cache_.find(vaddr_key);
    if (it != addr_cache_.end()) {
        auto [target, phys, sz] = it->second;
        if (target_node_id) {
            *target_node_id = target;
        }
        if (paddr) {
            *paddr = phys + (vaddr - vaddr_key);  // 加上页内偏移
        }
        if (size) {
            *size = sz - (vaddr - vaddr_key);
        }
        return true;
    }
    return false;
}

void UmmuDecoder::updateCache(uint64_t vaddr, uint32_t target_node_id, uint64_t paddr, uint64_t size)
{
    uint64_t vaddr_key = vaddr & PAGE_MASK;
    addr_cache_[vaddr_key] = std::make_tuple(target_node_id, paddr, size);
    ubsim::LogDebug("UmmuDecoder", "Node {}: Updated cache: vaddr=0x{:x} -> node={}, paddr=0x{:x}, size={}", node_id_,
                    vaddr_key, target_node_id, paddr, size);
}

bool UmmuDecoder::isLocalAccess(uint32_t target_node_id) const
{
    return target_node_id == node_id_;
}

// ========== 消息处理实现（供PortHandler调用）==========

void UmmuDecoder::handleGem5ReadWriteRequest(MemMessage *msg)
{
    if (!msg) {
        return;
    }

    MemMessageType msg_type = msg->getType();
    const char *type_str = (msg_type == MemMessageType::kReadReq) ? "READ" : "WRITE";

    ubsim::LogInfo("UmmuDecoder", "Node {}: [GEM5 {} REQ] ummu_ts={} msg_ts={} requestId={} addr=0x{:x} size={} src={}",
                   node_id_, type_str, last_timestamp_, msg->header.timestamp, msg->requestId, msg->address,
                   msg->lengthBytes, msg->sourceId);

    // 地址翻译（Decoder功能：出口转义）
    uint32_t target_node_id = 0;
    uint64_t paddr = 0;
    uint64_t actual_size = 0;

    if (!translate(msg, msg->address, &target_node_id, &paddr, &actual_size)) {
        // translate返回false，表示需要异步查询GA
        // 原始请求已被保存到pending_requests中，等待GA响应后继续处理
        ubsim::LogInfo("UmmuDecoder", "Node {}: Asynchronous query in progress for 0x{:x}, waiting for GA response",
                       node_id_, msg->address);
        return;
    }

    // 更新消息的目标节点和物理地址
    msg->targetId = target_node_id;
    msg->address = paddr;

    // 路由决策：本地还是远端
    if (isLocalAccess(target_node_id)) {
        ubsim::LogInfo("UmmuDecoder", "Node {}: Local access to Ramulator, paddr=0x{:x}", node_id_, paddr);
        forwardToRamulator(msg);
    } else {
        ubsim::LogInfo("UmmuDecoder", "Node {}: Remote access to NS3-UB, targetNode={}", node_id_, target_node_id);
        forwardToNs3(msg);
    }
}

void UmmuDecoder::handleGem5MallocFreeRequest(MemMessage *msg)
{
    if (!msg) {
        return;
    }

    MemMessageType msg_type = msg->getType();
    const char *type_str = (msg_type == MemMessageType::kMallocReq) ? "MALLOC" : "FREE";

    if (msg_type == MemMessageType::kMallocReq) {
        ubsim::LogInfo("UmmuDecoder", "Node {}: [GEM5 {} REQ] ummu_ts={} msg_ts={} requestId={} size={}", node_id_,
                       type_str, last_timestamp_, msg->header.timestamp, msg->requestId, msg->lengthBytes);
    } else {
        ubsim::LogInfo("UmmuDecoder", "Node {}: [GEM5 {} REQ] ummu_ts={} msg_ts={} requestId={} addr=0x{:x}", node_id_,
                       type_str, last_timestamp_, msg->header.timestamp, msg->requestId, msg->address);
    }

    // 转发请求到GA
    PortHandler *port = getPort(PortType::kGA);
    if (!port || !port->hasPort()) {
        ubsim::LogWarn("UmmuDecoder", "Node {}: GA port not available for {} request", node_id_, type_str);
        return;
    }

    // 复制消息并发送到GA
    MemMessage *out_msg = port->getPort().allocate_send_buffer(msg->header.timestamp);
    if (!out_msg) {
        ubsim::LogError("UmmuDecoder", "Node {}: Failed to allocate message for {} request", node_id_, type_str);
        return;
    }

    out_msg->requestId = msg->requestId;
    out_msg->address = msg->address;
    out_msg->lengthBytes = msg->lengthBytes;
    out_msg->sourceId = msg->sourceId;
    out_msg->targetId = msg->targetId;
    out_msg->setType(msg_type);

    if (!port->send(out_msg)) {
        ubsim::LogError("UmmuDecoder", "Node {}: Failed to send {} request to GA", node_id_, type_str);
        return;
    }

    ubsim::LogInfo("UmmuDecoder", "Node {}: Sent {} request to GA, requestId={}", node_id_, type_str, msg->requestId);
}

void UmmuDecoder::handleGAMallocResponse(MemMessage *msg)
{
    if (!msg) {
        return;
    }

    ubsim::LogInfo("UmmuDecoder", "Node {}: [GA MALLOC RESP] ummu_ts={} msg_ts={} requestId={}, vaddr=0x{:x}", node_id_,
                   last_timestamp_, msg->header.timestamp, msg->requestId, msg->address);

    // malloc响应不需要更新本地缓存（实际内存malloc但是未使用）
    // GA已经完成了地址映射和缓存，UMMU只需记录日志即可
}

void UmmuDecoder::handleGAFreeResponse(MemMessage *msg)
{
    if (!msg) {
        return;
    }

    ubsim::LogInfo("UmmuDecoder", "Node {}: [GA FREE RESP] ummu_ts={} msg_ts={} requestId={}, vaddr=0x{:x}", node_id_,
                   last_timestamp_, msg->header.timestamp, msg->requestId, msg->address);

    // free响应从本地缓存中移除对应的地址映射
    uint64_t vaddr_key = msg->address & PAGE_MASK;  // 页对齐
    addr_cache_.erase(vaddr_key);

    ubsim::LogInfo("UmmuDecoder", "Node {}: Removed from cache: vaddr=0x{:x}", node_id_, msg->address);
}

void UmmuDecoder::handleRamulatorReadResponse(MemMessage *msg)
{
    if (!msg) {
        return;
    }
    ubsim::LogInfo("UmmuDecoder", "Node {}: [RAMULATOR READ RESP] ummu_ts={} msg_ts={} requestId={}", node_id_,
                   last_timestamp_, msg->header.timestamp, msg->requestId);

    // 路由决策：targetId为本地则转发至gem5，反之转发至ns3
    if (isLocalAccess(msg->targetId)) {
        sendToGem5(msg);
    } else {
        forwardToNs3(msg);
    }
}

void UmmuDecoder::handleRamulatorWriteResponse(MemMessage *msg)
{
    if (!msg) {
        return;
    }
    ubsim::LogInfo("UmmuDecoder", "Node {}: [RAMULATOR WRITE RESP] ummu_ts={} msg_ts={} requestId={}", node_id_,
                   last_timestamp_, msg->header.timestamp, msg->requestId);
    // 路由决策：targetId为本地则转发至gem5，反之转发至ns3
    if (isLocalAccess(msg->targetId)) {
        sendToGem5(msg);
    } else {
        forwardToNs3(msg);
    }
}

void UmmuDecoder::handleNS3ReadResponse(MemMessage *msg)
{
    if (!msg) {
        return;
    }
    ubsim::LogInfo("UmmuDecoder", "Node {}: [NS3 READ RESP] ummu_ts={} msg_ts={} requestId={}", node_id_,
                   last_timestamp_, msg->header.timestamp, msg->requestId);
    // UMMU功能：输入地址转义
    sendToGem5(msg);
}

void UmmuDecoder::handleNS3WriteResponse(MemMessage *msg)
{
    if (!msg) {
        return;
    }
    ubsim::LogInfo("UmmuDecoder", "Node {}: [NS3 WRITE RESP] ummu_ts={} msg_ts={} requestId={}", node_id_,
                   last_timestamp_, msg->header.timestamp, msg->requestId);
    // UMMU功能：输入地址转义
    sendToGem5(msg);
}

void UmmuDecoder::handleRemoteReadRequest(MemMessage *msg)
{
    if (!msg) {
        return;
    }
    // 远端节点发来的读请求
    ubsim::LogInfo("UmmuDecoder", "Node {}: [REMOTE READ REQ] from node {} requestId={}", node_id_, msg->sourceId,
                   msg->requestId);
    // Gem5本地查询，会调用GA查表，模拟UMMU部分
    handleGem5ReadWriteRequest(msg);
}

void UmmuDecoder::handleRemoteWriteRequest(MemMessage *msg)
{
    if (!msg) {
        return;
    }
    // 远端节点发来的写请求
    ubsim::LogInfo("UmmuDecoder", "Node {}: [REMOTE WRITE REQ] from node {} requestId={}", node_id_, msg->sourceId,
                   msg->requestId);
    handleGem5ReadWriteRequest(msg);
}

// ========== 私有方法实现 ==========

bool UmmuDecoder::sendGenericMessage(PortType port_type, MemMessage *msg)
{
    PortHandler *port = getPort(port_type);
    if (!port || !port->hasPort() || !msg) {
        ubsim::LogWarn("UmmuDecoder", "Node {}: {} port not available", node_id_, getPortName(port_type));
        return false;
    }

    MemMessage *out_msg = port->getPort().allocate_send_buffer(msg->header.timestamp);
    if (!out_msg) {
        return false;
    }

    out_msg->requestId = msg->requestId;
    out_msg->address = msg->address;
    out_msg->lengthBytes = msg->lengthBytes;
    out_msg->sourceId = msg->sourceId;
    out_msg->targetId = msg->targetId;
    out_msg->setType(msg->getType());

    if (!port->send(out_msg)) {
        ubsim::LogError("UmmuDecoder", "Node {}: Failed to send to {}", node_id_, getPortName(port_type));
        return false;
    }

    ubsim::LogInfo("UmmuDecoder", "Node {}: Sent to {}, requestId={}, sourceNode={}, targetNode={}", node_id_,
        getPortName(port_type), msg->requestId, msg->sourceId, msg->targetId);

    return true;
}

bool UmmuDecoder::forwardToRamulator(MemMessage *msg)
{
    if (!msg) {
        return false;
    }
    return sendGenericMessage(PortType::kRamulator, msg);
}

bool UmmuDecoder::forwardToNs3(MemMessage *msg)
{
    if (!msg) {
        return false;
    }
    return sendGenericMessage(PortType::kNS3UB, msg);
}

bool UmmuDecoder::sendToGem5(MemMessage *msg)
{
    if (!msg) {
        return false;
    }
    return sendGenericMessage(PortType::kGem5, msg);
}

bool UmmuDecoder::sendAddressQueryRequest(MemMessage *original_msg, uint64_t vaddr)
{
    PortHandler *port = getPort(PortType::kGA);
    if (!port || !port->hasPort()) {
        ubsim::LogWarn("UmmuDecoder", "Node {}: GA port not available for address query (port={}, hasPort={})",
                       node_id_, port ? "exists" : "null", port ? port->hasPort() : false);
        return false;
    }

    ubsim::LogInfo("UmmuDecoder", "Node {}: Preparing to send address query to GA, vaddr=0x{:x}", node_id_, vaddr);

    // 生成唯一的查询请求ID（使用原子操作保证线程安全）
    uint64_t query_request_id = query_id_generator_.fetch_add(1);

    // 从原始请求中提取关键信息
    uint64_t original_request_id = original_msg->requestId;
    MemMessageType request_type = original_msg->getType();
    uint64_t length = original_msg->lengthBytes;
    uint32_t source_id = original_msg->sourceId;
    uint64_t timestamp = original_msg->header.timestamp;

    // 构建地址查询请求消息
    MemMessage *query_msg = port->getPort().allocate_send_buffer(timestamp);
    if (!query_msg) {
        ubsim::LogError("UmmuDecoder", "Node {}: Failed to allocate message for address query", node_id_);
        return false;
    }

    // 设置查询消息字段
    query_msg->header.timestamp = timestamp;
    query_msg->requestId = query_request_id;          // 使用查询请求ID
    query_msg->address = vaddr;                       // 虚拟地址
    query_msg->sourceId = source_id;                  // 请求节点ID（UMMU节点）
    query_msg->targetId = 0;                          // GA查询请求不需要使用targetId
    query_msg->lengthBytes = 0;                       // 不需要长度
    query_msg->setControl(MessageControl::kPayload);  // 标记为payload消息
    query_msg->setType(MemMessageType::kReadReq);     // 复用读请求类型

    ubsim::LogInfo(
        "UmmuDecoder",
        "Node {}: Allocated query message: source_id={} queryRequestId={}, originalRequestId={}, vaddr=0x{:x}",
        node_id_, query_msg->sourceId, query_request_id, original_request_id, vaddr);

    // 创建QueryRequestContext，只保存原始请求的关键信息
    QueryRequestContext context(original_request_id, request_type, vaddr, length, source_id, timestamp);

    // 保存查询上下文到pending_requests_中（使用查询请求ID作为key）
    pending_requests_[query_request_id] = std::move(context);

    ubsim::LogInfo("UmmuDecoder", "Node {}: Saved context: queryId={}, originalId={}, type={}", node_id_,
                   query_request_id, original_request_id, static_cast<int>(request_type));

    // 发送到GA
    bool send_result = port->send(query_msg);
    if (send_result) {
        ubsim::LogInfo("UmmuDecoder", "Node {}: [SEND SUCCESS] Address query sent to GA, queryId={}, vaddr=0x{:x}",
                       node_id_, query_request_id, vaddr);
    } else {
        ubsim::LogError("UmmuDecoder", "Node {}: [SEND FAILED] Failed to send address query to GA, vaddr=0x{:x}",
                        node_id_, vaddr);
        pending_requests_.erase(query_request_id);
    }

    // 异步发送
    return false;
}

/**
 * @brief 根据地址翻译结果决定目标端口类型
 *
 * @param target_node_id 目标节点ID
 * @param vaddr 虚拟地址
 * @param paddr 物理地址（输入/输出，远端访问时会被修改为vaddr）
 * @param size 大小
 * @return 目标端口类型
 */
PortType UmmuDecoder::determineTargetPortType(uint32_t target_node_id, uint64_t vaddr, uint64_t *paddr, uint64_t size)
{
    if (isLocalAccess(target_node_id)) {
        // 更新缓存
        updateCache(vaddr, target_node_id, *paddr, size);
        ubsim::LogInfo("UmmuDecoder", "Node {}: Resuming: Local access to Ramulator, paddr=0x{:x}", node_id_,
                       *paddr);
        return PortType::kRamulator;
    } else {
        // 检测到是远端访问，使用原始vaddr作为转发请求
        *paddr = vaddr;
        ubsim::LogInfo("UmmuDecoder", "Node {}: Resuming: Remote access to NS3-UB, targetNode={}", node_id_,
                       target_node_id);
        return PortType::kNS3UB;
    }
}

/**
 * @brief 构建并发送转发消息
 *
 * @param target_port 目标端口
 * @param context 查询上下文
 * @param target_node_id 目标节点ID
 * @param paddr 物理地址
 * @param timestamp 时间戳
 * @return true:成功，false:失败
 */
bool UmmuDecoder::sendGenericForwardMessage(PortType port_type, const QueryRequestContext &context, uint32_t target_node_id,
                                            uint64_t paddr, uint64_t timestamp)
{
    // 构建临时消息用于传递字段（由于系统无法保存MemMessage，因此在此重新构建信息）
    MemMessage forward_msg;
    forward_msg.header.timestamp = timestamp;
    forward_msg.requestId = context.request_id;
    forward_msg.address = paddr;
    forward_msg.lengthBytes = context.length;
    forward_msg.setType(context.request_type);
    forward_msg.sourceId = context.source_id;
    forward_msg.targetId = target_node_id;

    return sendGenericMessage(port_type, &forward_msg);
}

void UmmuDecoder::handleGAResponse(MemMessage *msg)
{
    if (!msg) {
        ubsim::LogWarn("UmmuDecoder", "Node {}: Received null GA response", node_id_);
        return;
    }

    ubsim::LogInfo(
        "UmmuDecoder",
        "Node {}: [GA Addr Translate RESP] ummu_ts={} msg_ts={} requestId={}, type={}",
        node_id_, last_timestamp_, msg->header.timestamp, msg->requestId, static_cast<int>(msg->getType()));

    // 检查是否是待处理的查询请求
    auto it = pending_requests_.find(msg->requestId);
    if (it == pending_requests_.end()) {
        ubsim::LogWarn("UmmuDecoder", "Node {}: GA response for unknown queryRequestId={}", node_id_, msg->requestId);
        return;
    }

    // 获取查询上下文
    QueryRequestContext &context = it->second;
    uint64_t vaddr = context.vaddr;

    // 从响应消息中提取地址翻译结果
    uint32_t target_node_id = msg->targetId;  // 目标节点ID
    uint64_t paddr = msg->address;            // 物理地址
    uint64_t size = 0;

    // 如果有payload，解析可用大小
    if (msg->hasPayload() && msg->payloadBytes() >= sizeof(uint64_t)) {
        size = *reinterpret_cast<uint64_t *>(msg->payload);
    }

    ubsim::LogInfo("UmmuDecoder", "Node {}: Address translation result: vaddr=0x{:x} -> node={}, paddr=0x{:x}, size={}",
                   node_id_, vaddr, target_node_id, paddr, size);

    // 根据地址翻译结果决定路由目标，paddr会在远端访问时会被修改为vaddr
    PortType target_port_type = determineTargetPortType(target_node_id, vaddr, &paddr, size);

    // 获取目标端口
    PortHandler *target_port = getPort(target_port_type);
    if (!target_port || !target_port->hasPort()) {
        ubsim::LogError("UmmuDecoder", "Node {}: Target port not available", node_id_);
        pending_requests_.erase(it);
        return;
    }

    // 构建并发送转发消息
    uint64_t timestamp = msg->header.timestamp;
    if (!sendGenericForwardMessage(target_port_type, context, target_node_id, paddr, timestamp)) {
        pending_requests_.erase(it);
        return;
    }

    // 清理查询上下文
    pending_requests_.erase(it);
    ubsim::LogInfo("UmmuDecoder", "Node {}: Address translation completed, request forwarded", node_id_);
}

}  // namespace ubsim