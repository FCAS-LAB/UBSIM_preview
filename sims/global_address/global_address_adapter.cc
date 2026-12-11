/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include "global_address_adapter.h"

#include <algorithm>
#include <cstring>

#include <adapter/logging/logger.h>
#include <adapter/utils/port_params_loader.h>

namespace ubsim {

/**
 * @brief 页大小常量（4KB）
 */
constexpr uint64_t PAGE_SIZE = 4096ULL;

/**
 * @brief 页掩码，用于地址对齐
 */
constexpr uint64_t PAGE_MASK = ~(PAGE_SIZE - 1);

/**
 * @brief 默认构造函数
 *
 * 初始化所有成员变量为默认值：
 * - 本地访问延迟：1000ps (1ns)
 * - 远端访问惩罚：5000ps (5ns)
 */
GlobalAddressAdapter::GlobalAddressAdapter()
    : ga_(nullptr),
      ports_(),
      num_nodes_(0),
      initialized_(false),
      access_latency_ps_(1000),          // 默认本地延迟 1ns
      remote_latency_penalty_ps_(5000),  // 默认远端惩罚 5ns
      read_request_count_(0),
      write_request_count_(0)
{
}

/**
 * @brief 析构函数
 */
GlobalAddressAdapter::~GlobalAddressAdapter() {}

/**
 * @brief 初始化GA Adapter
 *
 * @param num_nodes 节点数量，也是需要创建的端口数量
 * @param node_capacity 每个节点的物理内存容量（字节）
 * @param threshold 内存使用率阈值（0.0~1.0）
 * @return 初始化成功返回true，否则返回false
 *
 * 初始化流程：
 * 1. 检查是否已初始化，防止重复初始化
 * 2. 创建num_nodes个MemPort实例（mem-0到mem-{num_nodes-1}）
 * 3. 创建GlobalAddress实例进行地址管理
 */
bool GlobalAddressAdapter::init(uint32_t num_nodes, uint64_t node_capacity, float threshold)
{
    if (initialized_) {
        ubsim::LogWarn("GlobalAddressAdapter", "Already initialized!");
        return false;
    }

    num_nodes_ = num_nodes;

    // 清空端口容器
    ports_.clear();

    // 创建num_nodes个端口（mem-0到mem-{num_nodes-1}）
    PortParamsLoader loader;
    for (uint32_t i = 0; i < num_nodes; ++i) {
        std::string port_name = "mem-" + std::to_string(i);

        // 创建MemPort
        auto port = std::make_unique<MemPort>();

        // 从环境变量加载端口配置
        PortParams params;
        if (!loader.loadFromEnv(port_name, &params)) {
            ubsim::LogWarn("GlobalAddressAdapter", "Failed to load port params for {}, using defaults (node {})", port_name, i);
        }

        // 初始化端口
        if (!port->init(params)) {
            // 跳过初始化失败的端口
            ubsim::LogWarn("GlobalAddressAdapter", "Failed to initialize port {} (node {}), skip", port_name, i);
            continue;
        }

        ports_.push_back(std::move(port));
        ubsim::LogInfo("GlobalAddressAdapter", "Initialized port {}", port_name);
    }

    // 初始化 GlobalAddress 实例
    ga_ = std::make_unique<GlobalAddress>(num_nodes, node_capacity, threshold, true);

    initialized_ = true;

    ubsim::LogInfo("GlobalAddressAdapter", "Initialized with {} nodes, {} ports, capacity={}, threshold={}", num_nodes,
                   ports_.size(), node_capacity, threshold);

    return true;
}

/**
 * @brief 处理来自MemPort的消息
 */
void GlobalAddressAdapter::processMessages()
{
    if (!initialized_ || ports_.empty()) {
        return;
    }

    // GA强制要求no sync，因此用于receive的时间配置为0
    uint64_t timestamp = 0;

    // 轮询所有端口，接收并处理消息
    for (size_t port_idx = 0; port_idx < ports_.size(); ++port_idx) {
        ReceiveStatus status;

        // 接收消息并处理
        while (auto *msg = ports_[port_idx]->receive(timestamp, &status)) {
            if (msg == nullptr || status == ubsim::ReceiveStatus::kEmpty ||
                status == ubsim::ReceiveStatus::kPendingFuture) {
                // 当前管道已空，跳出内部收包循环
                break;
            }
            if (msg->isSync()) {
                // 忽略纯Sync消息
                continue;
            }

            ubsim::LogInfo("GlobalAddressAdapter",
                           "Received message from port {}: requestId={}, type={}, sourceId={}, address=0x{:x}",
                           port_idx, msg->requestId, static_cast<int>(msg->getType()), msg->sourceId, msg->address);

            switch (msg->getType()) {
                case MemMessageType::kReadReq:
                case MemMessageType::kWriteReq:
                    // 地址翻译请求
                    handleTranslateRequest(msg, port_idx);
                    break;

                case MemMessageType::kMallocReq:
                    // 内存分配请求
                    handleMallocRequest(msg, port_idx);
                    break;

                case MemMessageType::kFreeReq:
                    // 内存释放请求
                    handleFreeRequest(msg, port_idx);
                    break;

                default:
                    ubsim::LogWarn("GlobalAddressAdapter", "Unknown message type: {}", static_cast<int>(msg->getType()));
                    break;
            }
        }
    }
}

/**
 * @brief 处理地址翻译请求消息
 * @param msg 内存消息
 * @param port_idx 端口索引
 */
void GlobalAddressAdapter::handleTranslateRequest(MemMessage *msg, size_t port_idx)
{
    if (!msg || !ga_ || port_idx >= ports_.size()) {
        return;
    }

    // 从消息中提取虚拟地址和源节点ID
    uint64_t vaddr = msg->address;     // 虚拟地址
    uint32_t node_id = msg->sourceId;  // 请求节点ID

    // 返回的参数
    uint32_t target_node_id = 0;
    uint64_t paddr = 0;
    uint64_t size = 0;

    // 调用地址翻译（node_id与vaddr二元组作为唯一key）
    if (translate(node_id, vaddr, &target_node_id, &paddr, &size)) {
        // 构建响应消息
        MemMessage *resp = ports_[port_idx]->allocate_send_buffer(msg->header.timestamp + access_latency_ps_);
        if (!resp) {
            ubsim::LogError("GlobalAddressAdapter", "Failed to allocate response message");
            return;
        }

        // 设置响应字段
        resp->requestId = msg->requestId;
        resp->address = paddr;            // 物理地址
        resp->lengthBytes = size;         // 可用大小
        resp->sourceId = msg->sourceId;   // 源节点ID（请求发起节点）
        resp->targetId = target_node_id;  // 目标节点ID（物理内存所在节点）

        // 设置响应类型
        MemMessageType respType = (msg->getType() == MemMessageType::kReadReq) ? MemMessageType::kReadResp :
                                                                                 MemMessageType::kWriteResp;
        resp->setType(respType);

        // 发送响应
        if (!ports_[port_idx]->send(resp)) {
            ubsim::LogError("GlobalAddressAdapter", "Failed to send address translate response");
            return;
        }

        ubsim::LogInfo("GlobalAddressAdapter", "Address translate successful: vaddr=0x{:x} -> node={}, paddr=0x{:x}", vaddr,
                       target_node_id, paddr);
    } else {
        // 地址翻译失败，发送错误响应
        msg->setType(MemMessageType::kErrorResp);
        if (!ports_[port_idx]->send(msg)) {
            ubsim::LogError("GlobalAddressAdapter", "Failed to send error response");
        }
    }
}

/**
 * @brief 处理内存分配请求消息
 * @param msg 内存消息
 * @param port_idx 端口索引
 */
void GlobalAddressAdapter::handleMallocRequest(MemMessage *msg, size_t port_idx)
{
    if (!msg || !ga_ || port_idx >= ports_.size()) {
        return;
    }

    // 源节点ID作为请求节点，从lengthBytes字段获取大小
    uint32_t node_id = msg->sourceId;
    uint64_t size = msg->lengthBytes;

    uint64_t vaddr = 0;
    uint32_t target_node_id = 0;

    if (handleMalloc(node_id, size, &vaddr, &target_node_id)) {
        // 构建响应消息
        MemMessage *resp = ports_[port_idx]->allocate_send_buffer(msg->header.timestamp + access_latency_ps_);
        if (!resp) {
            return;
        }

        resp->requestId = msg->requestId;
        resp->address = vaddr;  // 分配的虚拟地址
        resp->lengthBytes = size;
        resp->sourceId = msg->sourceId;   // 源节点ID（请求发起节点）
        resp->targetId = target_node_id;  // 目标节点ID（物理内存所在节点）
        resp->setType(MemMessageType::kMallocResp);

        if (!ports_[port_idx]->send(resp)) {
            ubsim::LogError("GlobalAddressAdapter", "Failed to send malloc response");
        }

        ubsim::LogInfo("GlobalAddressAdapter", "Malloc successful: node={}, size={}, vaddr=0x{:x}, target_node={}", node_id, size,
                       vaddr, target_node_id);
    } else {
        msg->setType(MemMessageType::kErrorResp);
        if (!ports_[port_idx]->send(msg)) {
            ubsim::LogError("GlobalAddressAdapter", "Failed to send malloc error response");
        }
    }
}

/**
 * @brief 处理内存释放请求消息
 * @param msg 内存消息
 * @param port_idx 端口索引
 */
void GlobalAddressAdapter::handleFreeRequest(MemMessage *msg, size_t port_idx)
{
    if (!msg || !ga_ || port_idx >= ports_.size()) {
        return;
    }

    uint32_t node_id = msg->sourceId;
    uint64_t vaddr = msg->address;  // 虚拟地址

    if (handleFree(node_id, vaddr)) {
        // 查询虚拟地址对应的物理内存节点信息
        uint32_t target_node_id = 0;
        uint64_t paddr = 0;
        uint64_t size = 0;
        ga_->read(node_id, vaddr, 0, &target_node_id, &paddr, &size);

        MemMessage *resp = ports_[port_idx]->allocate_send_buffer(msg->header.timestamp + access_latency_ps_);
        if (!resp) {
            return;
        }

        resp->requestId = msg->requestId;
        resp->address = vaddr;
        resp->sourceId = msg->sourceId;           // 源节点ID（请求发起节点）
        resp->targetId = target_node_id;          // 目标节点ID（物理内存所在节点）
        resp->setType(MemMessageType::kFreeResp);
        resp->setControl(MessageControl::kSync);  // 标记为同步消息

        if (!ports_[port_idx]->send(resp)) {
            ubsim::LogError("GlobalAddressAdapter", "Failed to send free response");
        }

        ubsim::LogInfo("GlobalAddressAdapter", "Free successful: node={}, vaddr=0x{:x}, target_node={}", node_id, vaddr,
                       target_node_id);
    } else {
        msg->setType(MemMessageType::kErrorResp);
        if (!ports_[port_idx]->send(msg)) {
            ubsim::LogError("GlobalAddressAdapter", "Failed to send free error response");
        }
    }
}

/**
 * @brief 延迟分配与映射（内存未找到时的兜底方案）
 *
 * 当访存地址在 UMMU-Decoder 中未命中时，评估阈值并决定分配到本地或远端。
 * 实现懒加载机制：仅在首次访问未映射地址时才进行物理内存分配。
 *
 * @param source_node 发起请求的源节点
 * @param vaddr 触发缺页的虚拟地址
 * @param out_target_node 输出：最终分配的目标节点
 * @param out_paddr 输出：带有段内偏移的物理地址
 * @param out_size 输出：当前映射块剩余可用大小
 * @return 成功分配返回 true，OOM 返回 false
 */
bool GlobalAddressAdapter::lazyAllocateAndMap(uint32_t source_node,
                                              uint64_t vaddr,
                                              uint32_t &out_target_node,
                                              uint64_t &out_paddr,
                                              uint64_t &out_size)
{
    GANodeInfo *source_node_info = ga_->getNode(source_node);
    if (!source_node_info) {
        return false;
    }

    uint64_t vaddr_base = vaddr & PAGE_MASK;
    uint64_t aligned_size = PAGE_SIZE;

    // 路由决策
    uint32_t target_node_id = 0;
    if (ga_->canAllocateLocally(source_node, aligned_size)) {
        target_node_id = source_node;
    } else {
        // 使用 GlobalAddress 的通用方法查找第一个可分配的节点
        target_node_id = ga_->findFirstAvailableNode(source_node, aligned_size);
        if (target_node_id == UINT32_MAX) {
            ubsim::LogError("GlobalAddressAdapter", "Failed to allocate: no node has available memory for size {}", aligned_size);
            return false;
        }

        ubsim::LogWarn("GlobalAddressAdapter", "Threshold hit on Node {}, routing to Node {}", source_node, target_node_id);
    }

    GANodeInfo *target_node_info = ga_->getNode(target_node_id);
    if (!target_node_info) {
        return false;
    }

    uint64_t paddr_base = ga_->allocatePhysical(target_node_id, aligned_size, source_node);
    if (paddr_base == UINT64_MAX) {
        ubsim::LogError("GlobalAddressAdapter", "OOM: No memory on Node {}", target_node_id);
        return false;
    }

    // 建立映射
    ga_->mapVirtualAddress(source_node, vaddr_base, target_node_id, paddr_base, aligned_size);

    uint64_t offset = vaddr - vaddr_base;
    out_target_node = target_node_id;
    out_paddr = paddr_base + offset;
    out_size = aligned_size - offset;

    // 输出分配情况日志
    logAllocationInfo("LAZY_ALLOC", source_node, aligned_size, vaddr_base, paddr_base, target_node_id);

    return true;
}

/**
 * @brief 输出内存分配情况的详细日志
 *
 * @param allocation_type 分配类型（"MALLOC"或"LAZY_ALLOC"）
 * @param request_node_id 请求分配的节点ID
 * @param request_size 请求分配的大小
 * @param vaddr 分配的虚拟地址
 * @param paddr 分配的物理地址
 * @param target_node_id 实际分配的目标节点ID
 */
void GlobalAddressAdapter::logAllocationInfo(const std::string &allocation_type,
                                             uint32_t request_node_id,
                                             uint64_t request_size,
                                             uint64_t vaddr,
                                             uint64_t paddr,
                                             uint32_t target_node_id)
{
    // 获取目标节点的信息
    GANodeInfo *target_node = ga_->getNode(target_node_id);
    if (!target_node) {
        ubsim::LogWarn("GlobalAddressAdapter", "Failed to get node info for target_node={}", target_node_id);
        return;
    }

    uint64_t remaining = target_node->capacity - target_node->used;
    float usage_percent = (target_node->used * 100.0f) / target_node->capacity;
    float threshold_percent = target_node->threshold * 100.0f;

    ubsim::LogInfo("GlobalAddressAdapter", "[{} ALLOCATION SUCCESS]", allocation_type);
    ubsim::LogInfo("GlobalAddressAdapter", "  Request: node_id={}, request_size={} bytes (0x{:x})", request_node_id, request_size,
                   request_size);
    ubsim::LogInfo("GlobalAddressAdapter", "  Allocated: vaddr=0x{:x}, paddr=0x{:x}, target_node={}", vaddr, paddr,
                   target_node_id);
    ubsim::LogInfo("GlobalAddressAdapter", "  Target Node {} Info:", target_node_id);
    ubsim::LogInfo("GlobalAddressAdapter", "    Capacity: {} bytes (0x{:x})", target_node->capacity, target_node->capacity);
    ubsim::LogInfo("GlobalAddressAdapter", "    Used: {} bytes (0x{:x}) - {:.2f}%", target_node->used, target_node->used,
                   usage_percent);
    ubsim::LogInfo("GlobalAddressAdapter", "    Remaining: {} bytes (0x{:x})", remaining, remaining);
    ubsim::LogInfo("GlobalAddressAdapter", "    Threshold: {:.2f}% ({} bytes)", threshold_percent,
                   static_cast<uint64_t>(target_node->capacity * target_node->threshold));

    if (target_node_id != request_node_id) {
        ubsim::LogWarn("GlobalAddressAdapter", "    CROSS-NODE ALLOCATION: Request from node {} allocated on node {}",
                       request_node_id, target_node_id);
    }
}

/**
 * @brief 处理内存分配请求
 *
 * @param node_id 请求分配的节点ID
 * @param size 需要分配的大小（字节）
 * @param vaddr 输出：分配的虚拟地址
 * @param target_node_id 输出：实际物理内存所在的节点ID
 * @return 分配成功返回true，失败返回false
 */
bool GlobalAddressAdapter::handleMalloc(uint32_t node_id, uint64_t size, uint64_t *vaddr, uint32_t *target_node_id)
{
    if (!initialized_ || !ga_) {
        return false;
    }

    // 针对传入参数的校验
    if (vaddr == nullptr || target_node_id == nullptr) {
        return false;
    }

    ubsim::LogInfo("GlobalAddressAdapter", "[MALLOC REQUEST] node_id={}, request_size={} bytes (0x{:x} bytes)", node_id, size,
                   size);

    uint64_t allocated_vaddr = ga_->malloc(node_id, size);
    if (allocated_vaddr == UINT64_MAX) {
        ubsim::LogError("GlobalAddressAdapter", "[MALLOC FAILED] node_id={}, request_size={} bytes - OOM", node_id, size);
        return false;
    }

    uint32_t phys_node_id = 0;
    uint64_t paddr = 0;
    uint64_t actual_size = 0;

    ga_->read(node_id, allocated_vaddr, 0, &phys_node_id, &paddr, &actual_size);

    // 输出分配情况日志
    logAllocationInfo("MALLOC", node_id, size, allocated_vaddr, paddr, phys_node_id);

    if (vaddr) {
        *vaddr = allocated_vaddr;
    }
    if (target_node_id) {
        *target_node_id = phys_node_id;
    }

    return true;
}

/**
 * @brief 处理内存释放请求
 *
 * @param node_id 发起释放的节点ID
 * @param vaddr 需要释放的虚拟地址
 * @return 释放成功返回true，失败返回false
 */
bool GlobalAddressAdapter::handleFree(uint32_t node_id, uint64_t vaddr)
{
    if (!initialized_ || !ga_) {
        return false;
    }

    return ga_->free(node_id, vaddr);
}

// ========== GlobalAddressTable 接口实现 ==========

/**
 * @brief 地址翻译（GlobalAddressTable接口实现）
 *
 * @param node_id 请求节点ID
 * @param vaddr 虚拟地址
 * @param target_node_id 输出：目标节点ID
 * @param paddr 输出：物理地址
 * @param size 输出：可用大小
 * @return 翻译成功返回true
 */
bool GlobalAddressAdapter::translate(uint32_t node_id, uint64_t vaddr, uint32_t *target_node_id, uint64_t *paddr, uint64_t *size)
{
    if (!initialized_ || !ga_) {
        return false;
    }

    GANodeInfo *node = ga_->getNode(node_id);
    if (!node) {
        return false;
    }

    // 尝试进行地址翻译
    if (!ga_->read(node_id, vaddr, 0, target_node_id, paddr, size)) {
        // 如果地址未映射，尝试懒分配一块页大小的内存（匹配非malloc出来的内存）
        uint32_t out_target_node = 0;
        uint64_t out_paddr = 0;
        uint64_t out_size = 0;

        if (!lazyAllocateAndMap(node_id, vaddr, out_target_node, out_paddr, out_size)) {
            return false;
        }

        if (target_node_id) {
            *target_node_id = out_target_node;
        }
        if (paddr) {
            *paddr = out_paddr;
        }
        if (size) {
            *size = out_size;
        }
        return true;
    }

    return true;
}

}  // namespace ubsim