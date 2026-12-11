/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#ifndef UBSIM_UMMU_DECODER_H_
#define UBSIM_UMMU_DECODER_H_

#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include <map>
#include <tuple>
#include <atomic>

#include <adapter/message/memory_message.h>
#include <adapter/message/memory_message_types.hpp>
#include <adapter/port/memory_port.h>
#include <adapter/utils/port_params_loader.h>
#include <adapter/logging/logger.h>

#include "port_handler.h"

namespace ubsim {

/**
 * @brief UMMU-Decoder 类
 *
 * @details 独立的内存管理单元，负责：
 * - 上游：与Gem5一对一连接，接收内存请求
 * - 下游：连接GA（全局地址表）、NS3-UB（网络传输层）、Ramulator（本地内存访问）
 * - Decoder功能：出口地址转义（Gem5 -> NS3-UB or Ramulator）
 * - UMMU功能：输入地址转义（NS3-UB or Ramulator -> Gem5）
 */
class UmmuDecoder {
public:
    /**
     * @brief 构造函数
     * @param node_id 节点ID
     */
    explicit UmmuDecoder(uint32_t node_id);

    /**
     * @brief 默认析构函数
     */
    ~UmmuDecoder() = default;

    // 禁止拷贝
    UmmuDecoder(const UmmuDecoder &) = delete;
    UmmuDecoder &operator=(const UmmuDecoder &) = delete;

    // ========== 初始化接口 ==========

    /**
     * @brief 初始化UMMU-Decoder
     *
     * @param gem5_port_name Gem5端口名称（mem-0）
     * @param ga_port_name GA端口名称（mem-1）
     * @param ramulator_port_name Ramulator端口名称（mem-2）
     * @param ns3_port_name NS3-UB端口名称（mem-3）
     * @return 初始化成功返回true
     */
    bool init(const std::string &gem5_port_name, const std::string &ga_port_name,
              const std::string &ramulator_port_name, const std::string &ns3_port_name);

    // ========== 端口管理接口 ==========

    /**
     * @brief 注册端口处理器
     * @param type 端口类型
     * @param handler 端口处理器
     * @return 注册成功返回true
     */
    bool registerPort(PortType type, std::unique_ptr<PortHandler> handler);

    /**
     * @brief 获取端口处理器
     * @param type 端口类型
     * @return 端口处理器指针，不存在返回nullptr
     */
    PortHandler *getPort(PortType type)
    {
        auto it = ports_.find(type);
        return (it != ports_.end()) ? it->second.get() : nullptr;
    }

    /**
     * @brief 获取端口类型对应的名称
     * @param port_type 端口类型
     * @return 端口名称字符串
     */
    const char *getPortName(PortType port_type) const
    {
        switch (port_type) {
            case PortType::kGem5:
                return "Gem5";
            case PortType::kGA:
                return "GA";
            case PortType::kRamulator:
                return "Ramulator";
            case PortType::kNS3UB:
                return "NS3-UB";
            default:
                return "Unknown";
        }
    }

    /**
     * @brief 轮询所有端口处理消息
     */
    void pollAllPorts();

    // ========== 地址翻译接口（Decoder功能：出口转义）==========

    /**
     * @brief 翻译地址（Decoder功能）
     *
     * 接收来自Gem5的虚拟地址，查询缓存或GA获取物理地址和目标节点
     *
     * 注意：当需要异步查询GA时，original_msg会被保存到pending_requests_中，
     * 等待GA响应后继续处理。此时函数返回false，调用者不应继续处理该消息。
     *
     * @param original_msg 原始Gem5请求消息（用于异步查询时保存）
     * @param vaddr 虚拟地址
     * @param target_node_id 输出：目标节点ID
     * @param paddr 输出：物理地址
     * @param size 输出：可用大小
     * @return 翻译成功且同步返回true，需要异步查询GA返回false
     */
    bool translate(MemMessage *original_msg, uint64_t vaddr, uint32_t *target_node_id, uint64_t *paddr, uint64_t *size);

    /**
     * @brief 路由决策
     *
     * @param target_node_id 目标节点ID
     * @return 本地访问返回true，远端访问返回false
     */
    bool isLocalAccess(uint32_t target_node_id) const;

    // ========== 消息处理接口（供PortHandler调用）==========

    /**
     * @brief 处理来自Gem5的内存读写请求
     *
     * @param msg 内存消息
     */
    void handleGem5ReadWriteRequest(MemMessage *msg);

    /**
     * @brief 处理来自Gem5的内存分配请求（malloc/free）
     *
     * @param msg 内存消息
     */
    void handleGem5MallocFreeRequest(MemMessage *msg);

    /**
     * @brief 处理来自GA的地址翻译响应
     * @param msg 内存消息
     */
    void handleGAResponse(MemMessage *msg);

    /**
     * @brief 处理来自GA的malloc响应
     * @param msg 内存消息
     */
    void handleGAMallocResponse(MemMessage *msg);

    /**
     * @brief 处理来自GA的free响应
     * @param msg 内存消息
     */
    void handleGAFreeResponse(MemMessage *msg);

    /**
     * @brief 处理来自Ramulator的读响应
     * @param msg 内存消息
     */
    void handleRamulatorReadResponse(MemMessage *msg);

    /**
     * @brief 处理来自Ramulator的写响应
     * @param msg 内存消息
     */
    void handleRamulatorWriteResponse(MemMessage *msg);

    /**
     * @brief 处理来自NS3-UB的读响应
     * @param msg 内存消息
     */
    void handleNS3ReadResponse(MemMessage *msg);

    /**
     * @brief 处理来自NS3-UB的写响应
     * @param msg 内存消息
     */
    void handleNS3WriteResponse(MemMessage *msg);

    /**
     * @brief 处理远端节点发来的读请求
     * @param msg 内存消息
     */
    void handleRemoteReadRequest(MemMessage *msg);

    /**
     * @brief 处理远端节点发来的写请求
     * @param msg 内存消息
     */
    void handleRemoteWriteRequest(MemMessage *msg);

    // ========== 状态查询接口 ==========

    /**
     * @brief 获取节点ID
     * @return 节点ID
     */
    uint32_t nodeId() const
    {
        return node_id_;
    }

    /**
     * @brief 检查是否已初始化
     * @return 已初始化返回true
     */
    bool isInitialized() const
    {
        return initialized_;
    }

    /**
     * @brief 获取UMMU当前仿真时间戳
     * @return 当前仿真时间戳
     */
    uint64_t currentTimestamp() const
    {
        return last_timestamp_;
    }

    /**
     * @brief 检查是否收到结束信号
     * @return 需要退出返回true
     */
    bool shouldExit() const
    {
        return exit_flag_;
    }

    /**
     * @brief 设置结束信号
     */
    void setExitFlag()
    {
        exit_flag_ = true;
    }

    // ========== 缓存管理接口 ==========

    /**
     * @brief 查询地址缓存
     * @param vaddr 虚拟地址
     * @param target_node_id 输出：目标节点ID
     * @param paddr 输出：物理地址
     * @param size 输出：可用大小
     * @return 命中返回true
     */
    bool queryCache(uint64_t vaddr, uint32_t *target_node_id, uint64_t *paddr, uint64_t *size);

    /**
     * @brief 更新地址缓存
     * @param vaddr 虚拟地址
     * @param target_node_id 目标节点ID
     * @param paddr 物理地址
     * @param size 大小
     */
    void updateCache(uint64_t vaddr, uint32_t target_node_id, uint64_t paddr, uint64_t size);

    /**
     * @brief 清空缓存
     */
    void clearCache()
    {
        addr_cache_.clear();
    }

    /**
     * @brief 获取缓存大小
     * @return 缓存条目数
     */
    size_t cacheSize() const
    {
        return addr_cache_.size();
    }

private:
    /**
     * @brief 根据地址翻译结果决定目标端口类型
     *
     * @param target_node_id 目标节点ID
     * @param vaddr 虚拟地址
     * @param paddr 物理地址（输入/输出，远端访问时会被修改为vaddr）
     * @param size 大小
     * @return 目标端口类型
     */
    PortType determineTargetPortType(uint32_t target_node_id, uint64_t vaddr, uint64_t *paddr, uint64_t size);

    /**
     * @brief 转发请求到Ramulator（本地内存访问）
     * @param msg 内存消息
     * @return 成功返回true
     */
    bool forwardToRamulator(MemMessage *msg);

    /**
     * @brief 转发请求到NS3-UB（远端内存访问）
     * @param msg 内存消息
     * @return 成功返回true
     */
    bool forwardToNs3(MemMessage *msg);
    
        /**
     * @brief 发送响应到Gem5
     * @param msg 响应消息
     * @return 成功返回true
     */
    bool sendToGem5(MemMessage *msg);

    /**
     * @brief 查询请求上下文
     *
     * 保存原始Gem5请求的关键信息，用于在GA响应到达后恢复并继续处理请求
     * 注意：不保存MemMessage指针，只保存必要的信息
     */
    struct QueryRequestContext {
        uint64_t request_id;          // 原始请求ID
        MemMessageType request_type;  // 请求类型（读/写）
        uint64_t vaddr;               // 原始虚拟地址
        uint64_t length;              // 请求长度
        uint32_t source_id;           // 源节点ID（Gem5节点）
        uint64_t timestamp;           // 请求时间戳

        QueryRequestContext()
            : request_id(0),
              request_type(MemMessageType::kErrorResp),
              vaddr(0),
              length(0),
              source_id(0),
              timestamp(0)
        {
        }

        QueryRequestContext(uint64_t req_id, MemMessageType type, uint64_t addr, uint64_t len, uint32_t src_id,
                            uint64_t ts)
            : request_id(req_id),
              request_type(type),
              vaddr(addr),
              length(len),
              source_id(src_id),
              timestamp(ts)
        {
        }
    };

    /**
     * @brief 发送地址翻译请求到GA（缓存miss时调用）
     *
     * @param original_msg 原始Gem5请求消息
     * @param vaddr 虚拟地址
     * @return 成功返回true
     */
    bool sendAddressQueryRequest(MemMessage *original_msg, uint64_t vaddr);

    /**
     * @brief 通用消息发送函数
     *
     * @param port_type 端口类型
     * @param msg 源消息（用于复制字段）
     * @param source_id 源节点ID
     * @param target_id 目标节点ID（可选，默认使用msg->targetId）
     * @return 成功返回true
     */
    bool sendGenericMessage(PortType port_type, MemMessage *msg);

    /**
     * @brief 通用消息转发函数
     *
     * @param port_type 端口类型
     * @param context 查询上下文
     * @param target_node_id 目标节点ID
     * @param paddr 物理地址
     * @param timestamp 时间戳
     * @return 成功返回true
     */
    bool sendGenericForwardMessage(PortType port_type, const QueryRequestContext &context, uint32_t target_node_id,
                                uint64_t paddr, uint64_t timestamp);

private:
    /** 节点ID */
    uint32_t node_id_;

    /** 初始化标志 */
    bool initialized_;

    /** 退出标志 */
    bool exit_flag_;

    /** 端口处理器映射 */
    std::map<PortType, std::unique_ptr<PortHandler>> ports_;

    /** 上次同步的时间戳 */
    uint64_t last_timestamp_;

    /** 本地访问延迟 */
    uint64_t local_access_latency_ps_;

    /** 远端访问延迟惩罚 */
    uint64_t remote_access_latency_ps_;

    /** 待处理的请求映射（查询请求ID -> 查询上下文） */
    std::map<uint64_t, QueryRequestContext> pending_requests_;

    // ========== 地址缓存（GA表项全量缓存）==========

    /**
     * @brief 地址缓存
     *
     * Key: 虚拟地址（页对齐）
     * Value: (目标节点ID, 物理地址, 大小)
     */
    std::map<uint64_t, std::tuple<uint32_t, uint64_t, uint64_t>> addr_cache_;

    /** 查询请求ID生成器（原子操作保证线程安全） */
    static std::atomic<uint64_t> query_id_generator_;
};

}  // namespace ubsim

#endif  // UBSIM_UMMU_DECODER_H_