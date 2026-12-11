/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include <atomic>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <adapter/logging/logger.h>
#include <adapter/message/memory_message_types.hpp>
#include <adapter/port/memory_port.h>
#include <adapter/utils/port_params_loader.h>

#include "mem_common.h"

namespace {

std::atomic<bool> gStopRequested{false};

/** @brief 信号处理回调：仅设置全局停止标记。 */
void HandleStopSignal(int signo)
{
    if (signo == SIGINT || signo == SIGTERM) {
        gStopRequested.store(true, std::memory_order_relaxed);
    }
}

/** @brief 注册常见退出信号处理。 */
void RegisterSignalHandlers()
{
    std::signal(SIGINT, HandleStopSignal);
    std::signal(SIGTERM, HandleStopSignal);
}

/**
 * @brief 基础内存模拟器，负责处理读写请求并维护一段线性内存。
 *
 * 该类作为示例组件，主要用于验证 UBSIM 的端口协议、时序同步与
 * 消息收发链路。
 */
class BasicMem {
public:
    /**
     * @brief 程序入口：初始化端口并进入仿真循环。
     */
    int run(int argc, char* argv[])
    {
        (void)argc;
        (void)argv;
        ubsim::Logger::Instance().SetLevel(ubsim::LogLevel::kDebug);
        RegisterSignalHandlers();

        ubsim::LogInfo("basicmem", "starting size={} base_addr={} start_ts={}", memSize_, memBaseAddr_, currentTs_);

        ubsim::PortParams params{};
        ubsim::PortParamsLoader loader;
        if (!loader.loadFromEnv("mem-0", &params)) {
            ubsim::LogError("basicmem", "failed to load manager port");
            return EXIT_FAILURE;
        }
        ubsim::LogInfo("basicmem", "port endpoint={} mode={}", params.channel.zmqEndpoint, params.channel.zmqMode);

        memory_.assign(memSize_, 0);
        ubsim::MemPort memPort{};
        if (!memPort.init(params)) {
            ubsim::LogError("basicmem", "failed to attach to manager port");
            return EXIT_FAILURE;
        }

        ubsim::LogInfo("basicmem", "attached to manager port");
        runLoop(memPort);
        return EXIT_SUCCESS;
    }

private:
    /**
     * @brief 主循环：每个时间戳先同步，再拉取并处理输入消息。
     */
    void runLoop(ubsim::MemPort& memPort)
    {
        uint64_t nextTs = 0;
        while (!exiting_) {
            updateExitFlagFromSignal();
            if (exiting_) {
                ubsim::LogInfo("basicmem", "received stop signal, exiting at timestamp {}", currentTs_);
                break;
            }

            while (!memPort.emitSync(currentTs_)) {
                updateExitFlagFromSignal();
                if (exiting_) {
                    ubsim::LogInfo("basicmem", "received stop signal, exiting at timestamp {}", currentTs_);
                    return;
                }
                ubsim::LogWarn("basicmem", "sync failed at timestamp {}", currentTs_);
            }

            do {
                updateExitFlagFromSignal();
                if (exiting_) {
                    ubsim::LogInfo("basicmem", "received stop signal, exiting at timestamp {}", currentTs_);
                    return;
                }
                pollIn(memPort, currentTs_);
                nextTs = memPort.safeTimestamp(currentTs_);
            } while (!exiting_ && nextTs <= currentTs_);

            currentTs_ = nextTs;
        }
    }

    /** @brief 将信号标记同步到成员退出标记。 */
    void updateExitFlagFromSignal()
    {
        if (gStopRequested.load(std::memory_order_relaxed)) {
            exiting_ = true;
        }
    }

    /**
     * @brief 在指定时间戳拉取并分发一条输入消息。
     */
    void pollIn(ubsim::MemPort& memPort, uint64_t ts)
    {
        ubsim::ReceiveStatus status = ubsim::ReceiveStatus::kEmpty;
        ubsim::MemMsg* pkt = memPort.receive(ts, &status);
        if (pkt == nullptr || pkt->isSync()) {
            return;
        }
        dispatchRequest(memPort, pkt, ts);
    }

    /**
     * @brief 根据消息类型调用对应处理函数。
     */
    void dispatchRequest(ubsim::MemPort& memPort, const ubsim::MemMsg* pkt, uint64_t ts)
    {
        const auto type = pkt->getType();
        switch (type) {
            case ubsim::MemMessageType::kReadReq:
                handleReadReq(memPort, pkt, ts);
                return;
            case ubsim::MemMessageType::kWriteReq:
                handleWriteReq(memPort, pkt, ts);
                return;
            case ubsim::MemMessageType::kWritePosted:
                handleWritePosted(pkt);
                return;
            default:
                ubsim::LogWarn("basicmem", "unsupported In message type: {}", static_cast<uint16_t>(type));
                return;
        }
    }

    /**
     * @brief 处理读请求并回发读响应。
     *
     * 若越界访问，则返回全 0 数据，确保协议行为稳定且易于调试。
     */
    void handleReadReq(ubsim::MemPort& memPort, const ubsim::MemMsg* pkt, uint64_t ts)
    {
        const uint64_t addr = pkt->address;
        const uint64_t len = pkt->lengthBytes;
        ubsim::LogDebug("basicmem", "recv read addr={} len={}", addr, len);

        ubsim::MemMsg* respPkt = buildResponse(memPort, pkt, ts, ubsim::kMemReadResp);
        if (respPkt == nullptr) {
            ubsim::LogWarn("basicmem", "allocate read_resp failed req={}", pkt->requestId);
            return;
        }
        if (checkMemAccess(addr, len)) {
            const size_t offset = static_cast<size_t>(addr - memBaseAddr_);
            std::copy_n(memory_.data() + offset, len, respPkt->payload);
        } else {
            std::fill_n(respPkt->payload, len, 0);
        }

        ubsim::LogDebug("basicmem", "send read_resp req={} data={}", pkt->requestId,
                        ubsim::common::HexSnippet(respPkt->payload, len));
        if (!memPort.send(respPkt)) {
            ubsim::LogWarn("basicmem", "send read_resp failed req={}", pkt->requestId);
        }
    }

    /**
     * @brief 处理写请求：更新内存并回发写响应。
     */
    void handleWriteReq(ubsim::MemPort& memPort, const ubsim::MemMsg* pkt, uint64_t ts)
    {
        const uint64_t addr = pkt->address;
        const uint64_t len = pkt->lengthBytes;
        ubsim::LogDebug("basicmem", "recv write addr={} len={} data={}", addr, len,
                        ubsim::common::HexSnippet(pkt->payload, len));

        writeToMemory(addr, len, pkt->payload);

        ubsim::MemMsg* respPkt = buildResponse(memPort, pkt, ts, ubsim::kMemWriteResp);
        if (respPkt == nullptr) {
            ubsim::LogWarn("basicmem", "allocate write_resp failed req={}", pkt->requestId);
            return;
        }
        ubsim::LogDebug("basicmem", "send write_resp req={}", pkt->requestId);
        if (!memPort.send(respPkt)) {
            ubsim::LogWarn("basicmem", "send write_resp failed req={}", pkt->requestId);
        }
    }

    /**
     * @brief 处理 posted write 请求，仅落内存不回包。
     */
    void handleWritePosted(const ubsim::MemMsg* pkt)
    {
        const uint64_t addr = pkt->address;
        const uint64_t len = pkt->lengthBytes;
        ubsim::LogDebug("basicmem", "recv posted write addr={} len={} data={}", addr, len,
                        ubsim::common::HexSnippet(pkt->payload, len));
        writeToMemory(addr, len, pkt->payload);
    }

    /**
     * @brief 构造响应消息并填充通用字段。
     */
    ubsim::MemMsg* buildResponse(ubsim::MemPort& memPort, const ubsim::MemMsg* reqPkt, uint64_t ts,
                                 ubsim::MemMessageType responseType)
    {
        ubsim::MemMsg* respPkt = memPort.allocate_send_buffer(ts);
        if (respPkt == nullptr) {
            return nullptr;
        }
        respPkt->requestId = reqPkt->requestId;
        respPkt->address = reqPkt->address;
        respPkt->lengthBytes = reqPkt->lengthBytes;
        respPkt->sourceId = reqPkt->targetId;
        respPkt->targetId = reqPkt->sourceId;
        respPkt->setType(responseType);
        return respPkt;
    }

    /**
     * @brief 将 payload 写入模拟内存；越界写将被忽略并记录日志。
     */
    void writeToMemory(uint64_t addr, uint64_t len, const uint8_t* payload)
    {
        if (!checkMemAccess(addr, len)) {
            return;
        }
        const size_t offset = static_cast<size_t>(addr - memBaseAddr_);
        std::copy_n(payload, len, memory_.data() + offset);
    }

    /**
     * @brief 检查访问是否在内存窗口内，并防止整数溢出。
     */
    bool checkMemAccess(uint64_t addr, uint64_t size) const
    {
        if (addr < memBaseAddr_) {
            ubsim::LogWarn("basicmem", "memory access out of bounds: addr={} size={}", addr, size);
            return false;
        }

        const uint64_t localAddr = addr - memBaseAddr_;
        if (size > memSize_ || localAddr > (memSize_ - size)) {
            ubsim::LogWarn("basicmem", "memory access out of bounds: addr={} size={}", addr, size);
            return false;
        }
        return true;
    }

    bool exiting_ = false;
    uint64_t currentTs_ = 0;
    uint64_t memSize_ = 1024 * 1024;
    uint64_t memBaseAddr_ = 0;
    std::vector<uint8_t> memory_;
};

}  // namespace

int main(int argc, char* argv[])
{
    BasicMem app;
    return app.run(argc, argv);
}
