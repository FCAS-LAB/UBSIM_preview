/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#ifndef RAMULATOR_ADAPTER_H_
#define RAMULATOR_ADAPTER_H_

#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

// UBSIM 相关头文件
#include <adapter/logging/logger.h>
#include <adapter/message/memory_message_types.hpp>
#include <adapter/port/memory_port.h>
#include <adapter/utils/port_params_loader.h>

// Ramulator 2.0 相关头文件
#include <base/base.h>
#include <base/config.h>
#include <frontend/frontend.h>
#include <memory_system/memory_system.h>

#include "mem_common.h"

namespace ubsim {
namespace ramulator {

/**
 * @brief Ramulator 适配器类
 */
class RamulatorAdapter {
public:

    // 添加析构函数声明
    virtual ~RamulatorAdapter();

    /**
     * @brief 封装请求数据，避免回调中指针失效问题
     */
    struct RequestData {
        uint64_t addr;
        uint64_t req_id;
        uint64_t len;
        uint64_t source_id;
        uint64_t target_id;
        uint64_t port_index = 0;
        ubsim::MemMessageType msg_type;
        uint64_t timestamp;
        std::vector<uint8_t> payload;
    };

    /**
     * @brief 适配器运行入口
     * @param argc 命令行参数个数
     * @param argv 命令行参数数组
     * @return 程序退出码
     */
    int run(int argc, char* argv[]);

private:
    /**
     * @brief 主仿真循环
     */
    void runLoop();

    /**
     * @brief 轮询输入请求
     * @param timestamp 当前时间戳
     */
    void pollIn(uint64_t timestamp);

    /**
     * @brief 轮询指定 UBSIM 端口。
     */
    void pollInOnPort(ubsim::MemPort& port, uint64_t portIndex, uint64_t timestamp);

    bool emitSyncAll(uint64_t timestamp);
    uint64_t safeTimestampAll(uint64_t timestamp);

    /**
     * @brief 重试发送pending queue中的请求
     * @param timestamp 当前时间戳
     */
    void retryPendingRequests(uint64_t timestamp);

    /**
     * @brief 使用复制的 RequestData 处理请求，避免指针失效问题
     * @param reqData 请求数据
     */
    void dispatchRequest(const RequestData& reqData);

    /**
     * @brief 根据请求来源端口选择回包端口。
     */
    ubsim::MemPort& portFor(const RequestData& reqData);

    /**
     * @brief 处理读请求
     * @param reqData 请求数据
     */
    void handleReadReq(const RequestData& reqData);

    /**
     * @brief 处理写请求
     * @param reqData 请求数据
     */
    void handleWriteReq(const RequestData& reqData);

    /**
     * @brief 处理 Posted 写请求
     * @param reqData 请求数据
     */
    void handleWritePosted(const RequestData& reqData);

    /**
     * @brief 维护一个轻量 shadow memory，用于功能验证场景保存写入 payload。
     */
    void writeShadowMemory(const RequestData& reqData);

    /**
     * @brief 从 shadow memory 读取 payload，未写过的字节返回 0。
     */
    void readShadowMemory(const RequestData& reqData, uint8_t* out);

    /**
     * @brief 从信号更新退出标志
     */
    void updateExitFlagFromSignal();

    /**
     * @brief 解析用户入参，若异常，则返回false
     * @param argc 命令行参数个数
     * @param argv 命令行参数数组
     * @return 解析成功返回 true，否则返回 false
     */
    bool parseArgs(int argc, char* argv[]);

    ubsim::MemPort memPort_;                      ///< UBSIM 内存端口
    uint64_t currentTs_ = 0;                      ///< 当前时间戳
    bool exiting_ = false;                        ///< 退出标志
    double tCK_ = 1.0;                            ///< 时钟周期
    bool request_accepted_;                        ///< 请求接受标志
    bool showHelp_ = false;                       ///< 显示帮助标志

    Ramulator::IFrontEnd* ram_frontend_ = nullptr;    ///< Ramulator 前端
    Ramulator::IMemorySystem* ram_mem_system_ = nullptr; ///< Ramulator 内存系统
    std::string config_path_;                      ///< 配置文件路径
    std::vector<std::string> port_names_{"mem-0"}; ///< 一个 ramulator 进程可挂多个 UBSIM 端口
    std::deque<RequestData> pending_req_queue_;    ///< 待重试的请求队列
    std::unordered_map<uint64_t, uint8_t> shadowMemory_; ///< 功能验证用字节级内存镜像
    uint64_t shadowDebugReads_ = 0;
    uint64_t shadowDebugWrites_ = 0;
    uint64_t shadowDebugReadsAfterWrite_ = 0;
    std::vector<std::unique_ptr<ubsim::MemPort>> extraMemPorts_; ///< 额外端口，仅用于单进程服务多个 ns3 memory node

    /** 同步模式标志：1=强同步模式（kRequired），0=非同步模式（kDisabled） */
    int sync = 1;

    /** 非同步模式下的轮询间隔（ps），用于时间推进计算 */
    uint64_t pollInterval = 10 * 1000;
};

}  // namespace ramulator
}  // namespace ubsim

#endif  // RAMULATOR_ADAPTER_H_
