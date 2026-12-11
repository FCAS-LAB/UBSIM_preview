/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <queue>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <adapter/logging/logger.h>
#include <adapter/port/memory_port.h>
#include <adapter/utils/port_params_loader.h>

#include "mem_common.h"

namespace {

/**
 * @brief MemStim 示例流量发生器。
 *
 * 该类负责从 CSV Trace 或内建模式构造请求序列，
 * 并通过 MemPort 与下游内存模型进行请求/响应交互，
 * 同时在逻辑时间维度上执行同步与安全推进。
 */
class MemStim {
public:
    /**
     * @brief 应用主入口：初始化端口、装载请求并启动主循环。
     * @param argc 命令行参数个数。
     * @param argv 命令行参数数组。
     * @return 成功返回 0，失败返回 EXIT_FAILURE。
     */
    int run(int argc, char* argv[])
    {
        ubsim::Logger::Instance().SetLevel(ubsim::LogLevel::kDebug);

        if (!parseArgs(argc, argv)) {
            return EXIT_FAILURE;
        }
        if (showHelp_) {
            return 0;
        }

        ubsim::PortParams params{};
        ubsim::PortParamsLoader loader;
        if (!loader.loadFromEnv("mem-0", &params)) {
            ubsim::LogError("memstim", "failed to load manager port");
            return EXIT_FAILURE;
        }

        if (!memPort_.init(params)) {
            ubsim::LogError("memstim", "failed to attach to manager port");
            return EXIT_FAILURE;
        }

        if (!traceCsvPath_.empty()) {
            if (!loadTraceFromCsv(traceCsvPath_)) {
                ubsim::LogError("memstim", "failed to load trace csv '{}'", traceCsvPath_);
                return EXIT_FAILURE;
            }
        } else {
            requestQueue_ = buildBuiltinRequestQueue();
            traceSource_ = "builtin";
        }

        if (!validatePayloadLen()) {
            return EXIT_FAILURE;
        }

        ubsim::LogInfo("memstim", "starting source={} queued_ops={} startTs={}", traceSource_, requestQueue_.size(),
                       currentTs_);
        runLoop();
        return 0;
    }

private:
    /** @brief 记录在途请求的期望响应类型（读请求还包含响应数据缓冲区）。 */
    struct PendingResp {
        ubsim::MemMessageType expectedType = ubsim::MemMessageType::kReadResp;
        std::vector<uint8_t> expectedData;
    };

    /**
     * @brief 解析命令行参数。
     * @details 当前支持 --trace-csv <path> 与 --help；未指定 trace 时走内建流量模式。
     */
    bool parseArgs(int argc, char* argv[])
    {
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--trace-csv") {
                if (i + 1 >= argc) {
                    ubsim::LogError("memstim", "--trace-csv requires a path argument");
                    return false;
                }
                traceCsvPath_ = argv[++i];
            } else if (arg == "--help" || arg == "-h") {
                std::fprintf(stdout, "Usage: memstim [--trace-csv <path>]\n"
                                     "CSV format: timestamp_ps,op,addr,len,data_hex\n"
                                     "  op: read|r|write|w\n"
                                     "  data_hex: optional; write defaults to all-zero payload when omitted\n");
                showHelp_ = true;
                return true;
            } else {
                ubsim::LogError("memstim", "unsupported argument: {}", arg);
                return false;
            }
        }
        return true;
    }

    /**
     * @brief 从 CSV 文件加载请求，并按 launchTimestamp 稳定排序后入队。
     * @param path CSV 文件路径。
     * @return 加载成功返回 true。
     */
    bool loadTraceFromCsv(const std::string& path)
    {
        std::ifstream file(path);
        if (!file.is_open()) {
            ubsim::LogError("memstim", "cannot open csv file: {}", path);
            return false;
        }

        std::vector<ubsim::common::MemRequest> requests;
        std::string line;
        uint64_t nextReqId = 1;
        uint32_t lineNo = 0;
        while (std::getline(file, line)) {
            ++lineNo;
            ubsim::common::MemRequest req;
            bool shouldSkip = false;
            if (!ubsim::common::ParseTraceLine(line, lineNo, nextReqId, &req, &shouldSkip)) {
                return false;
            }
            if (shouldSkip) {
                continue;
            }

            ++nextReqId;
            requests.push_back(std::move(req));
        }

        if (requests.empty()) {
            ubsim::LogError("memstim", "no valid requests found in csv: {}", path);
            return false;
        }

        std::stable_sort(requests.begin(), requests.end(),
                         [](const ubsim::common::MemRequest& lhs, const ubsim::common::MemRequest& rhs) {
                             return lhs.launchTimestamp < rhs.launchTimestamp;
                         });

        requestQueue_ = {};
        for (const auto& req : requests) {
            requestQueue_.push(req);
        }

        traceSource_ = path;
        return true;
    }

    /**
     * @brief 校验队列中每条请求的长度是否超出通道可承载上限。
     * @return 全部合法返回 true；存在超限请求返回 false。
     */
    bool validatePayloadLen()
    {
        size_t maxPayloadBytes = 0;
        if (!getMaxPayloadBytes(&maxPayloadBytes)) {
            return false;
        }

        const size_t requestCount = requestQueue_.size();
        for (size_t i = 0; i < requestCount; ++i) {
            const ubsim::common::MemRequest req = requestQueue_.front();
            requestQueue_.pop();
            if (req.len > maxPayloadBytes) {
                ubsim::LogError("memstim", "request reqId={} len={} exceeds channel payload limit {}", req.reqId,
                                req.len, maxPayloadBytes);
                return false;
            }
            requestQueue_.push(std::move(req));
        }
        return true;
    }

    /**
     * @brief 主调度循环。
     * @details 在每个逻辑时间戳执行同步、发送/接收处理，并推进到 safeTimestamp。
     */
    void runLoop()
    {
        uint64_t nextTs = currentTs_;
        while (!exiting_) {
            while (!memPort_.emitSync(currentTs_)) {
                ubsim::LogWarn("memstim", "sync failed at timestamp {}", currentTs_);
            }

            do {
                poll(currentTs_);
                nextTs = memPort_.safeTimestamp(currentTs_);
                if (requestQueue_.empty() && pending_.empty()) {
                    ubsim::LogInfo("memstim", "all operations completed");
                    exiting_ = true;
                    break;
                }
            } while (!exiting_ && nextTs <= currentTs_);

            currentTs_ = nextTs;
        }
    }

    /**
     * @brief 在给定逻辑时间戳处理可发送请求与已到达响应。
     * @param ts 当前逻辑时间戳（ps）。
     */
    void poll(uint64_t ts)
    {
        size_t maxPayloadBytes = 0;
        if (!getMaxPayloadBytes(&maxPayloadBytes)) {
            exiting_ = true;
            return;
        }

        if (!pollSend(ts, maxPayloadBytes)) {
            exiting_ = true;
            return;
        }

        pollReceive(ts, maxPayloadBytes);
    }

    /**
     * @brief 处理当前时间戳可发射的请求。
     * @param ts 当前逻辑时间戳（ps）。
     * @param maxPayloadBytes 当前通道可承载的最大 payload 字节数。
     * @return 发送流程正常返回 true；遇到不可恢复错误返回 false。
     */
    bool pollSend(uint64_t ts, size_t maxPayloadBytes)
    {
        while (!requestQueue_.empty() && requestQueue_.front().launchTimestamp <= ts) {
            const ubsim::common::MemRequest& req = requestQueue_.front();
            if (req.len > maxPayloadBytes) {
                ubsim::LogError("memstim", "request reqId={} len={} exceeds payload buffer {}", req.reqId, req.len,
                                maxPayloadBytes);
                return false;
            }

            ubsim::MemMsg* pkt = memPort_.allocate_send_buffer(ts);
            if (pkt == nullptr) {
                ubsim::LogError("memstim", "allocate request failed reqId={} ts={}", req.reqId, ts);
                return false;
            }
            pkt->requestId = req.reqId;
            pkt->address = req.addr;
            pkt->lengthBytes = req.len;
            pkt->sourceId = 0;
            pkt->targetId = 0;
            pkt->setType(req.type);

            if (req.type == ubsim::kMemWriteReq) {
                std::copy_n(req.data.data(), req.len, pkt->payload);
                ubsim::LogDebug("memstim", "send write req={} addr={} len={} ts={} data={}", req.reqId, req.addr,
                                req.len, ts, ubsim::common::HexSnippet(req.data.data(), req.len));
                pending_[req.reqId] = {ubsim::kMemWriteResp, {}};
            } else if (req.type == ubsim::kMemReadReq) {
                ubsim::LogDebug("memstim", "send read req={} addr={} len={} ts={}", req.reqId, req.addr, req.len, ts);
                pending_[req.reqId] = {ubsim::kMemReadResp, std::vector<uint8_t>(req.len)};
            }

            if (!memPort_.send(pkt)) {
                ubsim::LogError("memstim", "send request failed reqId={} ts={}", req.reqId, ts);
                return false;
            }

            // Statistics logging for TX operations
            if (req.type == ubsim::kMemWriteReq) {
                ubsim::LogStatsInfo("memstim", "type=TX op=write reqId={} ts={} len={}", req.reqId, ts, req.len);
            } else if (req.type == ubsim::kMemReadReq) {
                ubsim::LogStatsInfo("memstim", "type=TX op=read reqId={} ts={} len={}", req.reqId, ts, req.len);
            }

            requestQueue_.pop();
        }
        return true;
    }

    /**
     * @brief 处理当前时间戳可接收的响应。
     * @param ts 当前逻辑时间戳（ps）。
     * @param maxPayloadBytes 当前通道可承载的最大 payload 字节数。
     */
    void pollReceive(uint64_t ts, size_t maxPayloadBytes)
    {
        ubsim::ReceiveStatus status = ubsim::ReceiveStatus::kEmpty;
        ubsim::MemMsg* pkt = memPort_.receive(ts, &status);
        if (pkt == nullptr || pkt->isSync()) {
            return;
        }

        auto it = pending_.find(pkt->requestId);
        if (it == pending_.end()) {
            ubsim::LogWarn("memstim", "received response for unknown reqId {}", pkt->requestId);
            return;
        }

        PendingResp& respInfo = it->second;
        const auto type = pkt->getType();
        if (type != respInfo.expectedType) {
            ubsim::LogWarn("memstim", "unexpected response type {} for reqId {}", static_cast<uint16_t>(type),
                           pkt->requestId);
            return;
        }

        if (type == ubsim::kMemReadResp) {
            if (pkt->lengthBytes < respInfo.expectedData.size() || pkt->lengthBytes > maxPayloadBytes) {
                ubsim::LogWarn("memstim", "invalid read_resp length reqId={} respLen={} expected={} max={}",
                               pkt->requestId, pkt->lengthBytes, respInfo.expectedData.size(), maxPayloadBytes);
                pending_.erase(it);
                return;
            }
            std::copy_n(pkt->payload, respInfo.expectedData.size(), respInfo.expectedData.data());
            ubsim::LogDebug("memstim", "recv read_resp req={} ts={} data={}", pkt->requestId, ts,
                            ubsim::common::HexSnippet(respInfo.expectedData.data(), respInfo.expectedData.size()));
            
            // Statistics logging for RX operations - read response with data
            ubsim::LogStatsInfo("memstim", "type=RX op=read_resp reqId={} ts={} len={}", pkt->requestId, ts, pkt->lengthBytes);
        } else if (type == ubsim::kMemWriteResp) {
            ubsim::LogDebug("memstim", "recv write_resp req={} ts={}", pkt->requestId, ts);
            
            // Statistics logging for RX operations - write response without data
            ubsim::LogStatsInfo("memstim", "type=RX op=write_resp reqId={} ts={}", pkt->requestId, ts);
        }
        pending_.erase(it);
    }

    /** @brief 获取当前通道可承载的最大 payload 字节数。 */
    bool getMaxPayloadBytes(size_t* maxPayloadBytes) const
    {
        const size_t maxMsgBytes = memPort_.maxMessageBytes();
        if (maxMsgBytes <= offsetof(ubsim::MemMsg, payload)) {
            ubsim::LogError("memstim", "invalid max message bytes from channel: {}", maxMsgBytes);
            return false;
        }
        *maxPayloadBytes = maxMsgBytes - offsetof(ubsim::MemMsg, payload);
        return true;
    }

    /**
     * @brief 构造内建流量队列。
     * @details 每个地址生成一组“写请求 + 读请求”，并按固定间隔交替发射。
     */
    std::queue<ubsim::common::MemRequest> buildBuiltinRequestQueue() const
    {
        std::queue<ubsim::common::MemRequest> requestQueue;
        for (uint64_t opIndex = 0; opIndex < numOps_; ++opIndex) {
            const uint64_t addr = baseAddr_ + opIndex * len_;

            ubsim::common::MemRequest writeReq;
            writeReq.type = ubsim::kMemWriteReq;
            writeReq.launchTimestamp = currentTs_ + 2 * opIndex * kSendInterval;
            writeReq.reqId = opIndex * 2 + 1;
            writeReq.addr = addr;
            writeReq.len = len_;
            writeReq.data.resize(len_);
            ubsim::common::FillPattern(&writeReq.data, opIndex);
            requestQueue.push(writeReq);

            ubsim::common::MemRequest readReq;
            readReq.type = ubsim::kMemReadReq;
            readReq.launchTimestamp = currentTs_ + (opIndex * 2 + 1) * kSendInterval;
            readReq.reqId = opIndex * 2 + 2;
            readReq.addr = addr;
            readReq.len = len_;
            requestQueue.push(readReq);
        }
        return requestQueue;
    }

    static constexpr uint64_t kNsToPs = 1000ULL;
    static constexpr uint64_t kSendInterval = 10ULL * kNsToPs;

    bool exiting_ = false;
    bool showHelp_ = false;
    uint64_t currentTs_ = 0;
    uint64_t baseAddr_ = 0;
    uint64_t numOps_ = 8;
    uint32_t len_ = 64;
    std::string traceCsvPath_;
    std::string traceSource_;
    ubsim::MemPort memPort_{};
    std::queue<ubsim::common::MemRequest> requestQueue_;
    std::unordered_map<uint64_t, PendingResp> pending_;
};

}  // namespace

int main(int argc, char* argv[])
{
    MemStim app;
    return app.run(argc, argv);
}
