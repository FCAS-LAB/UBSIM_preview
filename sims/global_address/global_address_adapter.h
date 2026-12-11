/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#ifndef UBSIM_GLOBAL_ADDRESS_ADAPTER_HH__
#define UBSIM_GLOBAL_ADDRESS_ADAPTER_HH__

#include <cstdint>
#include <string>
#include <memory>
#include <vector>

#include <adapter/port/memory_port.h>
#include "global_address.h"

namespace ubsim {

/**
 * @brief GA Adapter 类
 *
 * @details UBSIM 的全局地址管理组件，负责：
 * - 全局地址表管理
 * - 内存分配策略（本地优先，不足时跨节点借用）
 * - 处理来自 UMMU-Decoder 的地址翻译请求（通过消息）
 * - 通过 MemPort 与其他组件通信
 * - 时间同步，确保与下游模块时间一致
 *
 * 使用示例：
 * @code
 * GlobalAddressAdapter adapter;
 * adapter.init("ga", 2, 1024*1024, 0.8f);
 * uint64_t vaddr;
 * uint32_t target_node;
 * adapter.handleMalloc(0, 256, &vaddr, &target_node);
 * @endcode
 */
class GlobalAddressAdapter {
public:
    /**
     * @brief 默认构造函数
     */
    GlobalAddressAdapter();

    /**
     * @brief 析构函数
     */
    ~GlobalAddressAdapter();

    // 禁止拷贝
    GlobalAddressAdapter(const GlobalAddressAdapter &) = delete;
    GlobalAddressAdapter &operator=(const GlobalAddressAdapter &) = delete;

    // ========== 初始化接口 ==========

    /**
     * @brief 初始化GA Adapter（多端口版本）
     *
     * @param num_nodes 节点数量，也是需要创建的端口数量（mem-0到mem-{num_nodes-1}）
     * @param node_capacity 每个节点的物理内存容量（字节）
     * @param threshold 内存使用率阈值（0.0~1.0），超过此阈值时尝试跨节点分配
     * @return 初始化成功返回true，否则返回false
     */
    bool init(uint32_t num_nodes, uint64_t node_capacity, float threshold);

    // ========== 内存请求处理接口 ==========

    /**
     * @brief 处理内存分配请求
     *
     * @param node_id 请求分配的节点ID
     * @param size 需要分配的大小（字节）
     * @param vaddr 输出：分配的虚拟地址
     * @param target_node_id 输出：实际物理内存所在的节点ID
     * @return 分配成功返回true，失败返回false
     */
    bool handleMalloc(uint32_t node_id, uint64_t size, uint64_t *vaddr, uint32_t *target_node_id);

    /**
     * @brief 处理内存释放请求
     *
     * @param node_id 发起释放的节点ID
     * @param vaddr 需要释放的虚拟地址
     * @return 释放成功返回true，失败返回false
     */
    bool handleFree(uint32_t node_id, uint64_t vaddr);

    // ========== 消息处理接口 ==========

    /**
     * @brief 处理来自MemPort的消息
     *
     * 从端口接收消息并处理，包括地址翻译请求等
     */
    void processMessages();

    // ========== 延迟配置接口 ==========

    /**
     * @brief 设置本地访问延迟
     * @param delay_ps 延迟时间（皮秒）
     */
    void setAccessLatency(uint64_t delay_ps)
    {
        access_latency_ps_ = delay_ps;
    }
    uint64_t getAccessLatency() const
    {
        return access_latency_ps_;
    }

    /**
     * @brief 设置远端访问额外延迟惩罚 (Network Penalty)
     * @param delay_ps 延迟时间（皮秒）
     */
    void setRemoteLatencyPenalty(uint64_t delay_ps)
    {
        remote_latency_penalty_ps_ = delay_ps;
    }
    uint64_t getRemoteLatencyPenalty() const
    {
        return remote_latency_penalty_ps_;
    }

    // ========== 状态配置接口 ==========

    /**
     * @brief 检查适配器是否已初始化
     * @return 已初始化返回true
     */
    bool isInitialized() const
    {
        return initialized_;
    }

    // ========== 内部地址翻译接口 ==========

    /**
     * @brief 地址翻译（内部方法，供消息处理使用）
     *
     * @param node_id 请求节点ID
     * @param vaddr 虚拟地址
     * @param target_node_id 输出：目标节点ID
     * @param paddr 输出：物理地址
     * @param size 输出：可用大小
     * @return 翻译成功返回true
     */
    bool translate(uint32_t node_id, uint64_t vaddr, uint32_t *target_node_id, uint64_t *paddr, uint64_t *size);

    /**
     * @brief 获取节点数量（GlobalAddressTable接口实现）
     * @return 节点数量
     */
    uint32_t numNodes() const
    {
        return num_nodes_;
    }

    // ========== 公共接口 ==========

    /**
     * @brief 获取GlobalAddress实例（用于测试）
     * @return GlobalAddress指针
     */
    GlobalAddress *getGlobalAddress()
    {
        return ga_.get();
    }

    /**
     * @brief 获取MemPort实例
     * @param index 端口索引
     * @return MemPort指针
     */
    MemPort *getPort(size_t index)
    {
        if (index < ports_.size())
            return ports_[index].get();
        return nullptr;
    }

    /**
     * @brief 获取端口数量
     * @return 端口数量
     */
    uint32_t getPortCount() const
    {
        return ports_.size();
    }

private:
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
    void logAllocationInfo(const std::string &allocation_type, uint32_t request_node_id, uint64_t request_size,
                           uint64_t vaddr, uint64_t paddr, uint32_t target_node_id);
    // ========== 内部核心路由机制 ==========

    /**
     * @brief 延迟分配与映射 (首次访问即登记)
     *
     * @details 当访存地址在 UMMU 中未命中时调用，评估阈值并决定分配到本地或远端
     * 该函数实现懒加载机制：仅在首次访问未映射地址时才进行物理内存分配，
     * 根据当前内存使用情况决定是本地分配还是跨节点借用。
     *
     * @param source_node 发起请求的源节点
     * @param vaddr 触发缺页的虚拟地址（需页对齐）
     * @param out_target_node 输出：最终分配的目标节点
     * @param out_paddr 输出：带有段内偏移的物理地址
     * @param out_size 输出：当前映射块剩余可用大小
     * @return 成功分配返回 true，OOM 返回 false
     */
    bool lazyAllocateAndMap(uint32_t source_node, uint64_t vaddr, uint32_t &out_target_node, uint64_t &out_paddr,
                            uint64_t &out_size);

    /**
     * @brief 处理地址翻译请求消息
     * @param msg 内存消息
     * @param port_idx 端口索引
     */
    void handleTranslateRequest(MemMessage *msg, size_t port_idx);

    /**
     * @brief 处理内存分配请求消息
     * @param msg 内存消息
     * @param port_idx 端口索引
     */
    void handleMallocRequest(MemMessage *msg, size_t port_idx);

    /**
     * @brief 处理内存释放请求消息
     * @param msg 内存消息
     * @param port_idx 端口索引
     */
    void handleFreeRequest(MemMessage *msg, size_t port_idx);

    // ========== 内部组件 ==========

    /** 全局地址管理实例，负责跨节点内存分配和地址翻译 */
    std::unique_ptr<GlobalAddress> ga_;

    /** 内存端口容器，用于与其他组件通信 */
    std::vector<std::unique_ptr<MemPort>> ports_;

    /** 节点数量 */
    uint32_t num_nodes_;

    // ========== 配置参数 ==========

    /** 初始化标志，确保init只调用一次 */
    bool initialized_;

    // ========== 延迟参数 ==========

    /** 本地基础访问延迟（皮秒） */
    uint64_t access_latency_ps_;

    /** 远端访问附加延迟（皮秒），模拟网络跳步开销 */
    uint64_t remote_latency_penalty_ps_;

    // ========== 统计参数 ==========

    /** 读请求计数 */
    uint64_t read_request_count_;

    /** 写请求计数 */
    uint64_t write_request_count_;
};

}  // namespace ubsim

#endif  // UBSIM_GLOBAL_ADDRESS_ADAPTER_HH__
