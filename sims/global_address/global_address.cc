/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include "global_address.h"

#include <algorithm>
#include <iostream>

namespace ubsim {

// 页大小常量（4KB）
constexpr uint64_t PAGE_SIZE = 4096ULL;
constexpr uint64_t PAGE_MASK = ~(PAGE_SIZE - 1);

GlobalAddress::GlobalAddress(uint32_t num_nodes, uint64_t node_capacity, float threshold, bool exclude_lent)
    : num_nodes_(num_nodes),
      node_capacity_(node_capacity),
      threshold_(threshold)
{
    // 创建所有节点的GANodeInfo
    for (uint32_t i = 0; i < num_nodes; ++i) {
        auto node = std::make_unique<GANodeInfo>(i, node_capacity, threshold, exclude_lent);

        // 初始化物理页位图
        size_t num_pages = node_capacity / PAGE_SIZE;
        node->page_bitmap.resize(num_pages, false);

        nodes_.push_back(std::move(node));
    }
}

GANodeInfo *GlobalAddress::getNode(uint32_t node_id)
{
    if (node_id >= num_nodes_) {
        return nullptr;
    }
    return nodes_[node_id].get();
}

uint64_t GlobalAddress::alignToPage(uint64_t addr) const
{
    return (addr + PAGE_SIZE - 1) & PAGE_MASK;
}

bool GlobalAddress::canAllocateLocally(uint32_t node_id, uint64_t size) const
{
    if (node_id >= num_nodes_) {
        return false;
    }

    const GANodeInfo *node = nodes_[node_id].get();
    uint64_t used = node->used;

    float usage = static_cast<float>(used + size) / static_cast<float>(node->capacity);
    return usage <= node->threshold;
}

uint32_t GlobalAddress::findFirstAvailableNode(uint32_t exclude_node, uint64_t size)
{
    // 找到第一个满足canAllocateLocally条件的节点
    for (uint32_t i = 0; i < num_nodes_; ++i) {
        if (i == exclude_node) {
            continue;  // 跳过需要排除的节点
        }

        if (canAllocateLocally(i, size)) {
            return i;
        }
    }
    return UINT32_MAX;
}

uint64_t GlobalAddress::findFreePage(uint32_t node_id, uint64_t size)
{
    GANodeInfo *node = nodes_[node_id].get();
    if (!node) {
        return UINT64_MAX;
    }

    size_t num_pages = node->capacity / PAGE_SIZE;
    size_t needed_pages = (size + PAGE_SIZE - 1) / PAGE_SIZE;

    // 简单遍历查找连续空闲页
    for (size_t start = 0; start <= num_pages - needed_pages; ++start) {
        bool found = true;
        for (size_t i = 0; i < needed_pages; ++i) {
            if (node->page_bitmap[start + i]) {
                found = false;
                break;
            }
        }
        if (found) {
            return start * PAGE_SIZE;  // 返回物理地址
        }
    }

    return UINT64_MAX;
}

uint64_t GlobalAddress::allocatePage(uint32_t node_id, uint64_t size)
{
    GANodeInfo *node = nodes_[node_id].get();
    if (!node) {
        return UINT64_MAX;
    }

    uint64_t paddr = findFreePage(node_id, size);
    if (paddr == UINT64_MAX) {
        return UINT64_MAX;
    }

    // 标记已分配
    size_t start_page = paddr / PAGE_SIZE;
    size_t num_pages = (size + PAGE_SIZE - 1) / PAGE_SIZE;
    for (size_t i = 0; i < num_pages; ++i) {
        node->page_bitmap[start_page + i] = true;
    }

    node->used += size;
    return paddr;
}

void GlobalAddress::freePage(uint32_t node_id, uint64_t paddr, uint64_t size)
{
    GANodeInfo *node = nodes_[node_id].get();
    if (!node) {
        return;
    }

    size_t start_page = paddr / PAGE_SIZE;
    size_t num_pages = (size + PAGE_SIZE - 1) / PAGE_SIZE;
    for (size_t i = 0; i < num_pages; ++i) {
        node->page_bitmap[start_page + i] = false;
    }

    node->used -= size;
}

uint64_t GlobalAddress::allocatePhysical(uint32_t node_id, uint64_t size, uint32_t borrower_node_id)
{
    GANodeInfo *node = nodes_[node_id].get();
    if (!node) {
        return UINT64_MAX;
    }

    uint64_t paddr = allocatePage(node_id, size);
    if (paddr == UINT64_MAX) {
        return UINT64_MAX;
    }

    // 如果是借给其他节点使用，记录借用信息
    if (borrower_node_id != node_id && borrower_node_id < num_nodes_) {
        node->lent_memory[paddr] = std::make_pair(borrower_node_id, size);
    }

    return paddr;
}

bool GlobalAddress::freePhysical(uint32_t node_id, uint64_t paddr)
{
    GANodeInfo *node = nodes_[node_id].get();
    if (!node) {
        return false;
    }

    // 查找物理地址对应的借出记录
    auto it = node->lent_memory.find(paddr);
    if (it != node->lent_memory.end()) {
        // 收回借出的内存
        node->lent_memory.erase(it);
    }

    // 简单处理：假设每个页大小为PAGE_SIZE
    freePage(node_id, paddr, PAGE_SIZE);
    return true;
}

void GlobalAddress::mapVirtualAddress(uint32_t node_id, uint64_t vaddr, uint32_t target_node_id, uint64_t paddr,
                                      uint64_t size)
{
    GANodeInfo *node = nodes_[node_id].get();
    if (!node) {
        return;
    }

    uint64_t vaddr_key = vaddr & PAGE_MASK;
    node->v2p_table[vaddr_key] = std::make_tuple(target_node_id, paddr, size);

    // 反向映射
    node->p2v_table[paddr] = vaddr_key;
}

uint64_t GlobalAddress::malloc(uint32_t node_id, uint64_t size)
{
    if (node_id >= num_nodes_) {
        return UINT64_MAX;
    }

    GANodeInfo *node = nodes_[node_id].get();
    if (!node) {
        return UINT64_MAX;
    }

    // 页对齐
    size = alignToPage(size);
    // 1. 首先尝试本地分配
    if (canAllocateLocally(node_id, size)) {
        uint64_t paddr = allocatePhysical(node_id, size, node_id);
        if (paddr != UINT64_MAX) {
            // 虚拟地址使用节点ID和物理地址组合生成（简化处理）
            uint64_t vaddr = (static_cast<uint64_t>(node_id) << 48) | paddr;
            mapVirtualAddress(node_id, vaddr, node_id, paddr, size);
            return vaddr;
        }
    }

    // 2. 本地无法分配，尝试跨节点借用
    uint32_t lender_id = findFirstAvailableNode(node_id, size);
    if (lender_id == UINT32_MAX) {
        return UINT64_MAX;
    }

    uint64_t paddr = allocatePhysical(lender_id, size, node_id);
    if (paddr != UINT64_MAX) {
        // 在发起方(借方)节点创建虚拟地址映射，指向远端物理地址
        uint64_t vaddr = (static_cast<uint64_t>(node_id) << 48) | paddr;
        mapVirtualAddress(node_id, vaddr, lender_id, paddr, size);
        return vaddr;
    }

    return UINT64_MAX;
}

bool GlobalAddress::free(uint32_t node_id, uint64_t vaddr)
{
    if (node_id >= num_nodes_) {
        return false;
    }

    GANodeInfo *node = nodes_[node_id].get();
    if (!node) {
        return false;
    }

    uint64_t vaddr_key = vaddr & PAGE_MASK;
    auto it = node->v2p_table.find(vaddr_key);
    if (it == node->v2p_table.end()) {
        return false;  // 地址未映射
    }

    auto [target_node_id, paddr, mapped_size] = it->second;

    // 跨节点去释放真实的物理内存
    if (target_node_id >= num_nodes_) {
        return false;
    }

    // 移除虚拟地址映射
    node->v2p_table.erase(it);
    node->p2v_table.erase(paddr);

    return freePhysical(target_node_id, paddr);
}

bool GlobalAddress::read(uint32_t node_id, uint64_t vaddr, uint64_t size, uint32_t *out_target_node_id,
                         uint64_t *out_paddr, uint64_t *out_actual_size)
{
    if (node_id >= num_nodes_) {
        return false;
    }

    GANodeInfo *node = nodes_[node_id].get();
    if (!node) {
        return false;
    }

    // 匹配页号（页基址）
    uint64_t vaddr_key = vaddr & PAGE_MASK;
    auto it = node->v2p_table.find(vaddr_key);
    if (it == node->v2p_table.end()) {
        return false;  // 地址未映射
    }

    auto [target_node_id, paddr, mapped_size] = it->second;

    if (out_target_node_id) {
        *out_target_node_id = target_node_id;
    }
    if (out_paddr) {
        *out_paddr = paddr + (vaddr - vaddr_key);  // 加上页内偏移
    }
    if (out_actual_size) {
        *out_actual_size = mapped_size - (vaddr - vaddr_key);
    }

    return true;
}

bool GlobalAddress::write(uint32_t node_id, uint64_t vaddr, uint64_t size, uint32_t *out_target_node_id,
                          uint64_t *out_paddr, uint64_t *out_actual_size)
{
    // 与read使用相同的翻译逻辑
    return read(node_id, vaddr, size, out_target_node_id, out_paddr, out_actual_size);
}

}  // namespace ubsim