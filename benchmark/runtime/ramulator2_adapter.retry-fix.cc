/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include "ramulator2_adapter.h"

#include <csignal>
#include <cstdlib>
#include <iostream>
#include <deque>
#include <string>
#include <vector>

namespace ubsim {
namespace ramulator {

// 全局变量定义
std::atomic<bool> gStopRequested{false};

namespace {
constexpr uint64_t kDebugMailboxAddr = 0x70000000ULL;

/* A zero budget preserves the original behavior.  A positive budget limits
 * accepted Ramulator submissions per UBSIM poll, which keeps large H runs
 * from injecting one request per port at the same timestamp. */
uint64_t gSubmissionBudget = 0;
uint64_t gSubmissionsThisPoll = 0;

struct PendingResponse {
    RamulatorAdapter::RequestData reqData;
    bool isRead = false;
};

std::deque<PendingResponse> gPendingResponses;

bool submissionBudgetAvailable()
{
    return gSubmissionBudget == 0 || gSubmissionsThisPoll < gSubmissionBudget;
}

void noteAcceptedSubmission()
{
    ++gSubmissionsThisPoll;
}

uint64_t LoadLe64(const uint8_t* data, uint64_t len)
{
    uint64_t value = 0;
    const uint64_t n = len < 8 ? len : 8;
    for (uint64_t i = 0; i < n; ++i) {
        value |= static_cast<uint64_t>(data[i]) << (8 * i);
    }
    return value;
}
}  // namespace

// 函数实现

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

}  // namespace ramulator
}  // namespace ubsim

namespace ubsim {
namespace ramulator {

// RamulatorAdapter 成员函数实现
RamulatorAdapter::~RamulatorAdapter()
{
    ubsim::LogStatsCompleted("ramulator2");
}


int RamulatorAdapter::run(int argc, char* argv[])
    {
        RegisterSignalHandlers();
        ubsim::Logger::Instance().SetLevel(ubsim::LogLevel::kDebug);

        // 1. 解析参数
        if (!parseArgs(argc, argv)) {
            return EXIT_FAILURE;
        }

        if (showHelp_) {
            return EXIT_SUCCESS;
        }

        try {
            YAML::Node config = Ramulator::Config::parse_config_file(config_path_, {});
            ram_frontend_ = Ramulator::Factory::create_frontend(config);
            ram_mem_system_ = Ramulator::Factory::create_memory_system(config);

            ram_frontend_->connect_memory_system(ram_mem_system_);
            ram_mem_system_->connect_frontend(ram_frontend_);

            tCK_ = ram_mem_system_->get_tCK();
            tCK_ = tCK_ * 1000.0;
            ubsim::LogInfo("ramulator2", "Ramulator 2.0 loaded. tCK={}", tCK_);
        } catch (const std::exception& e) {
            ubsim::LogError("ramulator2", "Failed to init Ramulator: {}", e.what());
            return EXIT_FAILURE;
        }

        // 2. 初始化 UBSIM 端口
        ubsim::PortParams params{};
        ubsim::PortParamsLoader loader;
        if (!loader.loadFromEnv(port_names_.front(), &params)) {
            ubsim::LogError("ramulator2", "failed to load manager port from env: {}", port_names_.front());
            return EXIT_FAILURE;
        }

        if (!memPort_.init(params)) {
            ubsim::LogError("ramulator2", "failed to attach to manager port: {}", port_names_.front());
            return EXIT_FAILURE;
        }

        for (size_t i = 1; i < port_names_.size(); ++i) {
            ubsim::PortParams extraParams{};
            if (!loader.loadFromEnv(port_names_[i], &extraParams)) {
                ubsim::LogError("ramulator2", "failed to load extra port from env: {}", port_names_[i]);
                return EXIT_FAILURE;
            }
            auto extraPort = std::make_unique<ubsim::MemPort>();
            if (!extraPort->init(extraParams)) {
                ubsim::LogError("ramulator2", "failed to attach extra port: {}", port_names_[i]);
                return EXIT_FAILURE;
            }
            extraMemPorts_.push_back(std::move(extraPort));
            ubsim::LogInfo("ramulator2", "attached extra UBSIM port: {}", port_names_[i]);
        }

        // 根据同步模式设置sync标志和轮询间隔
        if (params.channel.syncMode == ubsim::SyncMode::kRequired) {
            sync = 1;
        } else {
            sync = 0;
        }
        pollInterval = params.channel.syncInterval;

        if (const char* budget = std::getenv("UBSIM_RAMULATOR_SUBMISSION_BUDGET")) {
            char* end = nullptr;
            const unsigned long long parsed = std::strtoull(budget, &end, 0);
            if (end != budget && *end == '\0') {
                gSubmissionBudget = static_cast<uint64_t>(parsed);
            }
        }
        ubsim::LogInfo("ramulator2", "submission budget per poll={}", gSubmissionBudget);

        ubsim::LogInfo("ramulator2", "attached to UBSIM port, starting simulation loop...");

        // 3. 运行主循环
        runLoop();

        // 4. 仿真结束
        ram_frontend_->finalize();
        ram_mem_system_->finalize();

        return EXIT_SUCCESS;
    }

    void RamulatorAdapter::runLoop()
    {
        uint64_t nextTs = 0;
        double lastTickTs = static_cast<double>(currentTs_);

        while (!exiting_) {
            updateExitFlagFromSignal();
            if (exiting_) {
                ubsim::LogInfo("ramulator2", "received stop signal, exiting at timestamp {}", currentTs_);
                break;
            }

            // 非同步模式：按轮询间隔直接推进时间
            if (sync == 0) {
                // A. 轮询输入请求
                pollIn(currentTs_);

                // B. 驱动 Ramulator 时钟周期 (Tick)
                while (static_cast<double>(currentTs_) >= lastTickTs + tCK_) {
                    ram_frontend_->tick();
                    ram_mem_system_->tick();
                    lastTickTs += tCK_;
                }

                nextTs = currentTs_ + pollInterval;
                ubsim::LogDebug("ramulator2", "advancing time (async): {} -> {}", currentTs_, nextTs);
                currentTs_ = nextTs;
                continue;
            }

            // 同步模式：等待UBSIM时间推进
            while (!emitSyncAll(currentTs_)) {
                updateExitFlagFromSignal();
                if (exiting_) {
                    ubsim::LogInfo("ramulator2", "received stop signal, exiting at timestamp {}", currentTs_);
                    return;
                }
                ubsim::LogWarn("ramulator2", "sync failed at timestamp {}, retrying...", currentTs_);
            }

            do {
                updateExitFlagFromSignal();
                if (exiting_) {
                    ubsim::LogInfo("ramulator2", "received stop signal, exiting at timestamp {}", currentTs_);
                    return;
                }
                // A. 轮询输入请求
                pollIn(currentTs_);

                // B. 驱动 Ramulator 时钟周期 (Tick)
                while (static_cast<double>(currentTs_) >= lastTickTs + tCK_) {
                    ram_frontend_->tick();
                    ram_mem_system_->tick();
                    lastTickTs += tCK_;
                }

                // C. 获取安全时间戳
                nextTs = safeTimestampAll(currentTs_);
            } while (!exiting_ && nextTs <= currentTs_);

            ubsim::LogDebug("ramulator2", "advancing time: {} -> {}", currentTs_, nextTs);
            currentTs_ = nextTs;
        }
    }

    void RamulatorAdapter::pollIn(uint64_t timestamp)
    {
        gSubmissionsThisPoll = 0;

        /* Responses can become temporarily back-pressured when many H256
         * ranks complete reads at the same simulated timestamp.  Retry them
         * before accepting more input so a full UBSIM send buffer cannot drop
         * a response and strand the guest. */
        size_t pendingResponses = gPendingResponses.size();
        while (pendingResponses != 0 && !gPendingResponses.empty()) {
            PendingResponse pending = std::move(gPendingResponses.front());
            gPendingResponses.pop_front();
            auto& port = portFor(pending.reqData);
            ubsim::MemMsg* respPkt = port.allocate_send_buffer(timestamp);
            if (respPkt == nullptr) {
                gPendingResponses.push_front(std::move(pending));
                break;
            }
            respPkt->requestId = pending.reqData.req_id;
            respPkt->address = pending.reqData.addr;
            respPkt->lengthBytes = pending.reqData.len;
            respPkt->sourceId = pending.reqData.target_id;
            respPkt->targetId = pending.reqData.source_id;
            respPkt->setType(pending.isRead ? ubsim::kMemReadResp : ubsim::kMemWriteResp);
            if (pending.isRead) {
                readShadowMemory(pending.reqData, respPkt->payload);
            }
            if (!port.send(respPkt)) {
                gPendingResponses.push_front(std::move(pending));
                break;
            }
            --pendingResponses;
        }

        // 首先尝试发送pending queue中的请求
        retryPendingRequests(timestamp);

        pollInOnPort(memPort_, 0, timestamp);
        for (size_t i = 0; i < extraMemPorts_.size(); ++i) {
            pollInOnPort(*extraMemPorts_[i], i + 1, timestamp);
        }
    }

    void RamulatorAdapter::pollInOnPort(ubsim::MemPort& port, uint64_t portIndex, uint64_t timestamp)
    {

        // 然后处理新收到的请求
        ubsim::ReceiveStatus status;
        ubsim::MemMsg* pkt = port.receive(timestamp, &status);

        if (pkt != nullptr && !pkt->isSync()) {
            // 复制关键数据到结构体，避免回调执行时原始指针失效
            RequestData reqData;
            reqData.addr = pkt->address;
            reqData.req_id = pkt->requestId;
            reqData.len = pkt->lengthBytes;
            reqData.source_id = pkt->sourceId;
            reqData.target_id = pkt->targetId;
            reqData.port_index = portIndex;
            reqData.msg_type = pkt->getType();
            reqData.timestamp = timestamp;
            reqData.payload.resize(reqData.len);
            std::copy_n(pkt->payload, reqData.len, reqData.payload.data());

            int type = 0;
            if (reqData.msg_type == ubsim::MemMessageType::kWriteReq ||
                reqData.msg_type == ubsim::MemMessageType::kWritePosted) {
                type = 1;
            }

            if (!submissionBudgetAvailable()) {
                pending_req_queue_.push_back(std::move(reqData));
                return;
            }

            ubsim::LogDebug("ramulator2", "sending request to ramulator: id={}, type={}, addr=0x{:x}, src={}",
                            reqData.req_id, type, reqData.addr, reqData.source_id);

            bool accepted = ram_frontend_->receive_external_requests(
                type, reqData.addr, 0,
                // Submission can reject the request. Keep reqData intact so
                // the retry queue retains its payload, as in retryPendingRequests.
                [this, reqData](Ramulator::Request &req) { this->dispatchRequest(reqData); });
            if (!accepted) {
                // 请求被拒绝，加入pending queue等待重试
                pending_req_queue_.push_back(reqData);
                ubsim::LogWarn("ramulator2", "Ramulator buffer full, queued req_id={}, addr=0x{:x}, queue_size={}",
                               reqData.req_id, reqData.addr, pending_req_queue_.size());
            } else {
                noteAcceptedSubmission();
                ubsim::LogDebug("ramulator2", "Ramulator accepted request.");
            }
        }
    }

    bool RamulatorAdapter::emitSyncAll(uint64_t timestamp)
    {
        bool ok = memPort_.emitSync(timestamp);
        for (auto& port : extraMemPorts_) {
            ok = port->emitSync(timestamp) && ok;
        }
        return ok;
    }

    uint64_t RamulatorAdapter::safeTimestampAll(uint64_t timestamp)
    {
        uint64_t safeTs = memPort_.safeTimestamp(timestamp);
        for (auto& port : extraMemPorts_) {
            uint64_t portSafeTs = port->safeTimestamp(timestamp);
            if (portSafeTs < safeTs) {
                safeTs = portSafeTs;
            }
        }
        return safeTs;
    }

    ubsim::MemPort& RamulatorAdapter::portFor(const RequestData& reqData)
    {
        if (reqData.port_index == 0) {
            return memPort_;
        }
        const uint64_t extraIndex = reqData.port_index - 1;
        if (extraIndex < extraMemPorts_.size()) {
            return *extraMemPorts_[extraIndex];
        }
        return memPort_;
    }

    void RamulatorAdapter::retryPendingRequests(uint64_t timestamp)
    {
        // 尝试发送pending queue中的请求，直到队列为空或Ramulator拒绝接受
        while (!pending_req_queue_.empty()) {
            if (!submissionBudgetAvailable()) {
                break;
            }
            // 取出队首请求的副本用于发送
            RequestData reqData = pending_req_queue_.front();

            int type = 0;
            if (reqData.msg_type == ubsim::MemMessageType::kWriteReq ||
                reqData.msg_type == ubsim::MemMessageType::kWritePosted) {
                type = 1;
            }

            ubsim::LogDebug("ramulator2", "retrying pending request: id={}, type={}, addr=0x{:x}",
                            reqData.req_id, type, reqData.addr);

            bool accepted = ram_frontend_->receive_external_requests(
                type, reqData.addr, 0,
                [this, reqData](Ramulator::Request &req) { this->dispatchRequest(reqData); });
            if (accepted) {
                // 请求被接受，从队列中移除
                pending_req_queue_.pop_front();
                noteAcceptedSubmission();
                ubsim::LogDebug("ramulator2", "pending request accepted, remaining in queue: {}",
                                pending_req_queue_.size());
            } else {
                // Ramulator仍然buffer满，停止重试，等待下一次轮询
                ubsim::LogDebug("ramulator2", "pending request still rejected, will retry later");
                break;
            }
        }
    }

    void RamulatorAdapter::dispatchRequest(const RequestData& reqData)
    {
        ubsim::LogDebug("ramulator2", "get response from Ramulator: id={}, completing at ts={}",
                        reqData.req_id, reqData.timestamp);
        switch (reqData.msg_type) {
            case ubsim::MemMessageType::kReadReq:
                handleReadReq(reqData);
                return;
            case ubsim::MemMessageType::kWriteReq:
                handleWriteReq(reqData);
                return;
            case ubsim::MemMessageType::kWritePosted:
                handleWritePosted(reqData);
                return;
            default:
                ubsim::LogWarn("ramulator2", "unsupported In message type: {}", static_cast<uint16_t>(reqData.msg_type));
                return;
        }
    }

    void RamulatorAdapter::handleReadReq(const RequestData& reqData)
    {
        ubsim::LogDebug("ramulator2", "recv read addr={} len={}", reqData.addr, reqData.len);

        // Stats logging for TX operation
        ubsim::LogStatsInfo("ramulator2", "type=TX op=read reqId={} ts={} len={}",
                            reqData.req_id, reqData.timestamp, reqData.len);

        auto& port = portFor(reqData);
        ubsim::MemMsg* respPkt = port.allocate_send_buffer(reqData.timestamp);
        if (respPkt == nullptr) {
            gPendingResponses.push_back(PendingResponse{reqData, true});
            ubsim::LogWarn("ramulator2", "queue read_resp retry req={} queue_size={}",
                           reqData.req_id, gPendingResponses.size());
            return;
        }
        respPkt->requestId = reqData.req_id;
        respPkt->address = reqData.addr;
        respPkt->lengthBytes = reqData.len;
        respPkt->sourceId = reqData.target_id;
        respPkt->targetId = reqData.source_id;
        respPkt->setType(ubsim::kMemReadResp);
        readShadowMemory(reqData, respPkt->payload);

        ubsim::LogDebug("ramulator2", "send read_resp req={} data={}", reqData.req_id,
                        ubsim::common::HexSnippet(respPkt->payload, reqData.len));

        // Stats logging for RX operation
        ubsim::LogStatsInfo("ramulator2", "type=RX op=read_resp reqId={} ts={} len={}",
                            reqData.req_id, reqData.timestamp, reqData.len);

        if (!port.send(respPkt)) {
            gPendingResponses.push_back(PendingResponse{reqData, true});
            ubsim::LogWarn("ramulator2", "queue read_resp retry req={} queue_size={}",
                           reqData.req_id, gPendingResponses.size());
        }
    }

    void RamulatorAdapter::handleWriteReq(const RequestData& reqData)
    {
        ubsim::LogDebug("ramulator2", "recv write addr={} len={} data={}", reqData.addr, reqData.len,
                        ubsim::common::HexSnippet(reqData.payload.data(), reqData.len));
        writeShadowMemory(reqData);

        // Stats logging for TX operation
        ubsim::LogStatsInfo("ramulator2", "type=TX op=write reqId={} ts={} len={}",
                            reqData.req_id, reqData.timestamp, reqData.len);

        auto& port = portFor(reqData);
        ubsim::MemMsg* respPkt = port.allocate_send_buffer(reqData.timestamp);
        if (respPkt == nullptr) {
            gPendingResponses.push_back(PendingResponse{reqData, false});
            ubsim::LogWarn("ramulator2", "queue write_resp retry req={} queue_size={}",
                           reqData.req_id, gPendingResponses.size());
            return;
        }
        respPkt->requestId = reqData.req_id;
        respPkt->address = reqData.addr;
        respPkt->lengthBytes = reqData.len;
        respPkt->sourceId = reqData.target_id;
        respPkt->targetId = reqData.source_id;
        respPkt->setType(ubsim::kMemWriteResp);

        ubsim::LogDebug("ramulator2", "send write_resp req={}", reqData.req_id);

        // Stats logging for RX operation
        ubsim::LogStatsInfo("ramulator2", "type=RX op=write_resp reqId={} ts={} len={}",
                            reqData.req_id, reqData.timestamp, reqData.len);

        if (!port.send(respPkt)) {
            gPendingResponses.push_back(PendingResponse{reqData, false});
            ubsim::LogWarn("ramulator2", "queue write_resp retry req={} queue_size={}",
                           reqData.req_id, gPendingResponses.size());
        }
    }

    void RamulatorAdapter::handleWritePosted(const RequestData& reqData)
    {
        ubsim::LogDebug("ramulator2", "recv posted write addr={} len={} data={}", reqData.addr, reqData.len,
                        ubsim::common::HexSnippet(reqData.payload.data(), reqData.len));
        writeShadowMemory(reqData);
    }

    void RamulatorAdapter::writeShadowMemory(const RequestData& reqData)
    {
        for (uint64_t i = 0; i < reqData.len; ++i) {
            shadowMemory_[reqData.addr + i] = reqData.payload[i];
        }
        if (reqData.addr == kDebugMailboxAddr && shadowDebugWrites_ < 16) {
            ++shadowDebugWrites_;
            shadowDebugReadsAfterWrite_ = 16;
            ubsim::LogStatsInfo("ramulator2",
                                "shadow_write addr=0x{:x} len={} src={} dst={} port={} first8=0x{:016x}",
                                reqData.addr, reqData.len, reqData.source_id, reqData.target_id,
                                reqData.port_index, LoadLe64(reqData.payload.data(), reqData.len));
        }
    }

    void RamulatorAdapter::readShadowMemory(const RequestData& reqData, uint8_t* out)
    {
        for (uint64_t i = 0; i < reqData.len; ++i) {
            auto it = shadowMemory_.find(reqData.addr + i);
            out[i] = (it == shadowMemory_.end()) ? 0 : it->second;
        }
        if (reqData.addr == kDebugMailboxAddr &&
            (shadowDebugReads_ < 16 || shadowDebugReadsAfterWrite_ > 0)) {
            ++shadowDebugReads_;
            if (shadowDebugReadsAfterWrite_ > 0) {
                --shadowDebugReadsAfterWrite_;
            }
            ubsim::LogStatsInfo("ramulator2",
                                "shadow_read addr=0x{:x} len={} src={} dst={} port={} first8=0x{:016x}",
                                reqData.addr, reqData.len, reqData.source_id, reqData.target_id,
                                reqData.port_index, LoadLe64(out, reqData.len));
        }
    }

    void RamulatorAdapter::updateExitFlagFromSignal()
    {
        if (gStopRequested.load(std::memory_order_relaxed)) {
            exiting_ = true;
        }
    }

    bool RamulatorAdapter::parseArgs(int argc, char* argv[])
    {
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--config-file") {
                if (i + 1 >= argc) {
                    ubsim::LogError("ramulator2", "--config-file requires a path argument");
                    return false;
                }
                config_path_ = argv[++i];
            } else if (arg == "--ports") {
                if (i + 1 >= argc) {
                    ubsim::LogError("ramulator2", "--ports requires a comma-separated port list");
                    return false;
                }
                port_names_.clear();
                std::string ports = argv[++i];
                size_t start = 0;
                while (start <= ports.size()) {
                    size_t comma = ports.find(',', start);
                    std::string port = ports.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
                    if (!port.empty()) {
                        port_names_.push_back(port);
                    }
                    if (comma == std::string::npos) {
                        break;
                    }
                    start = comma + 1;
                }
                if (port_names_.empty()) {
                    ubsim::LogError("ramulator2", "--ports did not contain any valid port names");
                    return false;
                }
            } else if (arg == "--help" || arg == "-h") {
                std::fprintf(stdout, "Usage: adapter [--config-file <path>]\n");
                showHelp_ = true;
                return true;
            } else {
                ubsim::LogError("ramulator2", "unsupported argument: {}", arg);
                return false;
            }
        }
        return true;
    }

}  // namespace ramulator
}  // namespace ubsim


int main(int argc, char* argv[])
{
    ubsim::ramulator::RamulatorAdapter app;
    return app.run(argc, argv);
}
