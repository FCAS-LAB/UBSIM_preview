/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#ifndef UBSIM_GA_GLOBAL_ADDRESS_H_
#define UBSIM_GA_GLOBAL_ADDRESS_H_

#include <cstdint>
#include <memory>
#include <vector>
#include <map>
#include <set>
#include <tuple>

namespace ubsim {

/**
 * @brief GA内部节点信息结构
 *
 * @details GA独立维护每个节点的地址映射信息，不依赖UMMU
 * 每个节点包含：
 * - 本地物理内存池信息
 * - 虚拟地址到物理地址的映射表
 * - 内存借用信息
 */
struct GANodeInfo {
    /** 节点ID */
    uint32_t node_id;

    /** 本地物理内存容量 */
    uint64_t capacity;

    /** 当前已使用内存 */
    uint64_t used;

    /** 内存使用率阈值 */
    float threshold;

    /** 借出的内存是否不计入本地使用量 */
    bool exclude_lent;

    /** 虚拟地址到物理地址的映射表
     *  Key: 虚拟地址（页对齐）
     *  Value: (目标节点ID, 物理地址, 大小)
     */
    std::map<uint64_t, std::tuple<uint32_t, uint64_t, uint64_t>> v2p_table;

    /** 物理地址到虚拟地址的反向映射 */
    std::map<uint64_t, uint64_t> p2v_table;

    /** 借用当前节点内存的其他节点 */
    std::map<uint64_t, std::pair<uint32_t, uint64_t>> lent_memory;

    /** 物理页分配位图 */
    std::vector<bool> page_bitmap;

    GANodeInfo(uint32_t id, uint64_t cap, float thresh, bool exclude)
        : node_id(id),
          capacity(cap),
          used(0),
          threshold(thresh),
          exclude_lent(exclude)
    {
    }
};

/**
 * @brief GlobalAddress 类
 *
 * @details GA的全局地址管理组件，完全独立于UMMU-Decoder
 * 负责：
 * - 管理多个节点的地址信息（每个节点一个GANodeInfo）
 * - 内存分配（本地优先，不足时跨节点借用）
 * - 内存释放（自动找到目标节点释放）
 * - 虚拟地址到物理地址的翻译（支持跨节点访问）
 *
 * GA作为纯查询接口组件，不涉及时间线概念。
 */
class GlobalAddress {
public:
    /**
     * @brief 构造 GlobalAddress 实例
     * @param num_nodes 节点数量
     * @param node_capacity 每个节点的物理内存容量 (bytes)
     * @param threshold 内存使用率阈值 (0.0 ~ 1.0)，超过此阈值时尝试从其他节点借用
     * @param exclude_lent 借出的内存是否不计入本地使用量
     */
    GlobalAddress(uint32_t num_nodes, uint64_t node_capacity, float threshold, bool exclude_lent = true);

    ~GlobalAddress() = default;

    // 禁止拷贝
    GlobalAddress(const GlobalAddress &) = delete;
    GlobalAddress &operator=(const GlobalAddress &) = delete;

    // ========== 内存分配/释放接口 ==========

    /**
     * @brief 显式分配内存 (供外部 Malloc 请求使用)
     * @param node_id 请求分配的节点ID
     * @param size 需要分配的大小 (bytes)
     * @return 返回分配的虚拟地址，失败返回 UINT64_MAX
     */
    uint64_t malloc(uint32_t node_id, uint64_t size);

    /**
     * @brief 释放内存
     * @param node_id 发起释放的节点ID
     * @param vaddr 需要释放的虚拟地址
     * @return 成功返回 true
     */
    bool free(uint32_t node_id, uint64_t vaddr);

    // ========== 地址翻译接口 ==========

    /**
     * @brief 读操作地址翻译
     * @param node_id 发起读操作的节点ID
     * @param vaddr 虚拟地址
     * @param size 读操作的大小
     * @param target_node_id 输出：实际物理内存所在的节点ID
     * @param paddr 输出：物理地址
     * @param actual_size 输出：实际可读的大小
     * @return 成功返回 true
     */
    bool read(uint32_t node_id, uint64_t vaddr, uint64_t size, uint32_t *target_node_id, uint64_t *paddr,
              uint64_t *actual_size);

    /**
     * @brief 写操作地址翻译
     * @param node_id 发起写操作的节点ID
     * @param vaddr 虚拟地址
     * @param size 写操作的大小
     * @param target_node_id 输出：实际物理内存所在的节点ID
     * @param paddr 输出：物理地址
     * @param actual_size 输出：实际可写的大小
     * @return 成功返回 true
     */
    bool write(uint32_t node_id, uint64_t vaddr, uint64_t size, uint32_t *target_node_id, uint64_t *paddr,
               uint64_t *actual_size);

    // ========== 节点查询接口 ==========

    /**
     * @brief 获取指定节点的信息
     * @param node_id 节点ID
     * @return 返回GANodeInfo指针
     */
    GANodeInfo *getNode(uint32_t node_id);

    /**
     * @brief 获取节点数量
     * @return 节点数量
     */
    uint32_t numNodes() const
    {
        return num_nodes_;
    }

    // ========== 路由决策接口（供GaAdapter使用）==========

    /**
     * @brief 检查是否可以在本地分配
     * @param node_id 节点ID
     * @param size 需要的大小
     * @return 可以分配返回true
     */
    bool canAllocateLocally(uint32_t node_id, uint64_t size) const;

    /**
     * @brief 寻找第一个可分配的节点（跳过指定节点）
     * @param exclude_node 需要跳过的节点ID
     * @param size 需要分配的大小
     * @return 返回第一个可分配节点的ID，失败返回 UINT32_MAX
     */
    uint32_t findFirstAvailableNode(uint32_t exclude_node, uint64_t size);

    /**
     * @brief 分配物理内存
     * @param node_id 节点ID
     * @param size 大小
     * @param borrower_node_id 借用节点ID
     * @return 物理地址，失败返回 UINT64_MAX
     */
    uint64_t allocatePhysical(uint32_t node_id, uint64_t size, uint32_t borrower_node_id);

    /**
     * @brief 映射虚拟地址
     * @param node_id 节点ID
     * @param vaddr 虚拟地址
     * @param target_node_id 目标节点ID
     * @param paddr 物理地址
     * @param size 大小
     */
    void mapVirtualAddress(uint32_t node_id, uint64_t vaddr, uint32_t target_node_id, uint64_t paddr, uint64_t size);

private:
    /**
     * @brief 页大小常量（4KB）
     */
    static constexpr uint64_t PAGE_SIZE = 4096ULL;

    /**
     * @brief 地址对齐
     */
    uint64_t alignToPage(uint64_t addr) const;

    /**
     * @brief 释放物理内存
     * @param node_id 节点ID
     * @param paddr 物理地址
     * @return 成功返回true
     */
    bool freePhysical(uint32_t node_id, uint64_t paddr);

    /**
     * @brief 查找空闲物理页
     * @param node_id 节点ID
     * @param size 需要的大小
     * @return 找到返回起始地址，否则返回 UINT64_MAX
     */
    uint64_t findFreePage(uint32_t node_id, uint64_t size);

    /**
     * @brief 分配物理页
     * @param node_id 节点ID
     * @param size 需要的大小
     * @return 分配成功返回起始地址
     */
    uint64_t allocatePage(uint32_t node_id, uint64_t size);

    /**
     * @brief 释放物理页
     * @param node_id 节点ID
     * @param paddr 起始地址
     * @param size 大小
     */
    void freePage(uint32_t node_id, uint64_t paddr, uint64_t size);

    // 节点数量
    uint32_t num_nodes_;

    // 每个节点的物理内存容量
    uint64_t node_capacity_;

    // 内存使用率阈值
    float threshold_;

    // 每个节点的地址信息
    std::vector<std::unique_ptr<GANodeInfo>> nodes_;
};

}  // namespace ubsim

#endif  // UBSIM_GA_GLOBAL_ADDRESS_H_