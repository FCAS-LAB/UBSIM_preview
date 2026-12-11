/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#ifndef UBSIM_PORT_HANDLER_H_
#define UBSIM_PORT_HANDLER_H_

#include <memory>
#include <string>

#include <adapter/message/memory_message.h>
#include <adapter/port/memory_port.h>
#include <adapter/utils/port_params_loader.h>
#include <adapter/logging/logger.h>

namespace ubsim {

// 前向声明
class UmmuDecoder;

/**
 * @brief 端口类型枚举
 */
enum class PortType {
    kGem5,       // 上游仿真器
    kGA,         // 全局地址表
    kRamulator,  // 本地内存控制器
    kNS3UB,      // 远端网络模拟
    kCustom      // 自定义扩展
};

/**
 * @brief 端口处理器接口
 *
 * 所有外部组件(Gem5/GA/Ramulator/NS3-UB)都实现此接口
 * 便于后续扩展新组件，实现可插拔特性
 */
class PortHandler {
public:
    /**
     * @brief 构造函数
     * @param owner 所属的UmmuDecoder实例
     * @param port_name 端口名称（用于从环境变量加载配置）
     */
    explicit PortHandler(UmmuDecoder *owner, const std::string &port_name);

    /**
     * @brief 虚析构函数
     */
    virtual ~PortHandler() = default;

    // 禁止拷贝
    PortHandler(const PortHandler &) = delete;
    PortHandler &operator=(const PortHandler &) = delete;

    // 允许移动
    PortHandler(PortHandler &&) = default;
    PortHandler &operator=(PortHandler &&) = default;

    /**
     * @brief 获取端口名称
     * @return 端口名称
     */
    virtual std::string getPortName() const
    {
        return port_name_;
    }

    /**
     * @brief 获取处理器类型
     * @return 端口类型
     */
    virtual PortType getType() const = 0;

    /**
     * @brief 初始化端口
     * @return 初始化成功返回true
     */
    virtual bool init();

    /**
     * @brief 处理接收到的消息
     * @param msg 消息指针
     */
    virtual void handleMessage(MemMessage *msg) = 0;

    /**
     * @brief 轮询处理消息
     * @param timestamp 当前时间戳
     */
    virtual void poll(uint64_t timestamp);

    /**
     * @brief 发送消息
     * @param msg 消息指针
     * @return 发送成功返回true
     */
    virtual bool send(MemMessage *msg);

    /**
     * @brief 检查是否已初始化
     * @return 已初始化返回true
     */
    bool isInitialized() const
    {
        return initialized_;
    }

    /**
     * @brief 检查是否有端口连接
     * @return 有端口返回true
     */
    bool hasPort() const
    {
        return isInitialized();
    }

    /**
     * @brief 获取端口
     * @return 端口引用
     */
    MemPort &getPort()
    {
        return port_;
    }

protected:
    /** 所属的UmmuDecoder实例 */
    UmmuDecoder *owner_;

    /** 端口名称 */
    std::string port_name_;

    /** 端口是否已初始化 */
    bool initialized_;

    /** 内存端口 */
    MemPort port_;
};

/**
 * @brief Gem5端口处理器
 *
 * 处理来自Gem5的内存请求(read/write)
 */
class Gem5PortHandler : public PortHandler {
public:
    explicit Gem5PortHandler(UmmuDecoder *owner, const std::string &port_name) : PortHandler(owner, port_name) {}

    PortType getType() const override
    {
        return PortType::kGem5;
    }

    void handleMessage(MemMessage *msg) override;
};

/**
 * @brief GA端口处理器
 *
 * 处理与全局地址表的通信，包括地址翻译请求
 */
class GAPortHandler : public PortHandler {
public:
    explicit GAPortHandler(UmmuDecoder *owner, const std::string &port_name) : PortHandler(owner, port_name) {}

    PortType getType() const override
    {
        return PortType::kGA;
    }

    void handleMessage(MemMessage *msg) override;
};

/**
 * @brief Ramulator端口处理器
 *
 * 处理本地内存控制器的响应
 */
class RamulatorPortHandler : public PortHandler {
public:
    explicit RamulatorPortHandler(UmmuDecoder *owner, const std::string &port_name) : PortHandler(owner, port_name) {}

    PortType getType() const override
    {
        return PortType::kRamulator;
    }

    void handleMessage(MemMessage *msg) override;
};

/**
 * @brief NS3-UB端口处理器
 *
 * 处理远端网络模拟器的响应
 */
class Ns3UbPortHandler : public PortHandler {
public:
    explicit Ns3UbPortHandler(UmmuDecoder *owner, const std::string &port_name) : PortHandler(owner, port_name) {}

    PortType getType() const override
    {
        return PortType::kNS3UB;
    }

    void handleMessage(MemMessage *msg) override;
};

}  // namespace ubsim

#endif  // UBSIM_PORT_HANDLER_H_