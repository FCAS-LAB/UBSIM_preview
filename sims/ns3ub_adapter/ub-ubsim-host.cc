// SPDX-License-Identifier: GPL-2.0-only
#include "ns3/ub-utils.h"
#include "ns3/ubsim-network-control.h"

#include <adapter/logging/logger.h>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <signal.h>
#include <stdexcept>
#include <vector>

using namespace utils;

void SignalHandler(int signum)
{
    (void)signum;
    ::ubsim::LogStatsCompleted("ns3-ub");
    exit(0);
}

namespace {

void CheckExampleProcess()
{
    if (UbTrafficGen::Get()->IsCompleted()) {
        Simulator::Stop();
    } else if (!Simulator::IsFinished()) {
        Simulator::Schedule(MicroSeconds(100), &CheckExampleProcess);
    }
}

class FlowTrace
{
public:
    void Open(const string& configPath)
    {
        m_file.exceptions(std::ios::failbit | std::ios::badbit);
        m_file.open(configPath + "/flow_events.csv");
        m_file << "event,task_id,time_ps\n";
    }

    void Expect(std::size_t tasks) { m_remaining = tasks; }

    void Connect(Ptr<UbApp> app)
    {
        app->TraceConnectWithoutContext("MemTaskStartsNotify", MakeCallback(&FlowTrace::Start, this));
        app->TraceConnectWithoutContext("MemTaskCompletesNotify", MakeCallback(&FlowTrace::Complete, this));
        app->TraceConnectWithoutContext("WqeTaskStartsNotify", MakeCallback(&FlowTrace::StartWqe, this));
        app->TraceConnectWithoutContext("WqeTaskCompletesNotify", MakeCallback(&FlowTrace::CompleteWqe, this));
    }

    void Finish()
    {
        m_file << "simulation_end,," << Simulator::Now().GetPicoSeconds() << '\n';
        m_file.close();
    }

private:
    void Start(uint32_t, uint32_t id)
    {
        m_file << "start," << id << ',' << Simulator::Now().GetPicoSeconds() << '\n';
    }

    void Complete(uint32_t, uint32_t id)
    {
        m_file << "complete," << id << ',' << Simulator::Now().GetPicoSeconds() << '\n';
        if (--m_remaining == 0) {
            // UbApp marks the task complete after invoking this trace callback.
            Simulator::ScheduleNow([] {
                if (UbTrafficGen::Get()->IsCompleted()) {
                    Simulator::Stop();
                }
            });
        }
    }

    void StartWqe(uint32_t node, uint32_t, uint32_t id) { Start(node, id); }
    void CompleteWqe(uint32_t node, uint32_t, uint32_t id) { Complete(node, id); }

    std::ofstream m_file;
    std::size_t m_remaining = 0;
};

bool UsesExternalMemory()
{
    auto defaults = CreateObject<UbMemoryManager>();
    BooleanValue memDev, upperDev;
    defaults->GetAttribute("UseUbsimMemDev", memDev);
    defaults->GetAttribute("UseUbSimUpperDev", upperDev);
    return memDev.Get() || upperDev.Get();
}

void RunCase(const string& configPath, FlowTrace* flowTrace)
{
    UbUtils::Get()->CreateTraceDir();
    string NodeConfigFile = configPath + "/node.csv";
    UbUtils::Get()->CreateNode(NodeConfigFile);
    string TopoConfigFile = configPath + "/topology.csv";
    UbUtils::Get()->CreateTopo(TopoConfigFile);
    string RouterConfigFile = configPath + "/routing_table.csv";
    UbUtils::Get()->AddRoutingTable(RouterConfigFile);
    string TpConfigFile = configPath + "/transport_channel.csv";
    TpConnectionManager retConnectionManager = UbUtils::Get()->CreateTp(TpConfigFile);
    UbUtils::Get()->TopoTraceConnect();
    string TrafficConfigFile = configPath + "/traffic.csv";
    auto trafficData = UbUtils::Get()->ReadTrafficCSV(TrafficConfigFile);
    if (flowTrace) {
        flowTrace->Expect(trafficData.size());
    }

    BooleanValue gFaultEnable;
    UbUtils::Get()->g_fault_enable.GetValue(gFaultEnable);
    if (gFaultEnable.Get()) {
        string FaultConfigFile = configPath + "/fault.csv";
        if (!std::filesystem::is_regular_file(FaultConfigFile)) {
            throw std::runtime_error("Fault injection requires " + FaultConfigFile);
        }
        UbUtils::Get()->InitFaultMoudle(FaultConfigFile);
    }

    UbUtils::Get()->PrintTimestamp("Start Client.");
    for (auto& record : trafficData) {
        auto node = NodeList::GetNode(record.sourceNode);
        if (node->GetNApplications() == 0) {
            Ptr<UbApp> client = CreateObject<UbApp>();
            node->AddApplication(client);
            client->GetTpnConn(retConnectionManager.GetConnectionManagerByNode(record.sourceNode));
            UbUtils::Get()->ClientTraceConnect(record.sourceNode);
            if (flowTrace) {
                flowTrace->Connect(client);
            }
        }
        UbTrafficGen::Get()->AddTask(record);
    }
}

} // namespace

int main(int argc, char* argv[])
{
    std::vector<char*> queryArgv;
    queryArgv.push_back(argv[0]);
    for (int i = 1; i < argc; ++i) {
        string arg = string(argv[i]);
        if (arg == "--control-endpoint" && i + 1 < argc) {
            ++i;
            continue;
        }
        if (arg.rfind("--control-endpoint=", 0) == 0 || arg == "--control-initial-work" ||
            arg == "--standalone") {
            continue;
        }
        queryArgv.push_back(argv[i]);
    }
    if (UbUtils::Get()->QueryAttributeInfor(static_cast<int>(queryArgv.size()), queryArgv.data())) {
        return 0;
    }

    auto start = std::chrono::high_resolution_clock::now();
    Time::SetResolution(Time::PS);
    ns3::LogComponentEnableAll(LOG_PREFIX_TIME);

    string configPath = "scratch/2nodes_single-tp";
    string controlEndpoint;
    bool controlInitialWork = false;
    bool forceStandalone = false;
    for (int i = 1; i < argc; ++i) {
        string arg = string(argv[i]);
        if (arg == "--control-endpoint" && i + 1 < argc) {
            controlEndpoint = string(argv[++i]);
        } else if (arg.rfind("--control-endpoint=", 0) == 0) {
            controlEndpoint = arg.substr(string("--control-endpoint=").size());
        } else if (arg == "--control-initial-work") {
            controlInitialWork = true;
        } else if (arg == "--standalone") {
            forceStandalone = true;
        } else if (!arg.empty() && arg[0] != '-') {
            configPath = arg;
        }
    }

    string runCase = "Run case: " + configPath;
    ::ubsim::LogStatsInfo("ns3-ub", "{}", runCase);
    UbUtils::Get()->PrintTimestamp(runCase);
    if (forceStandalone && !controlEndpoint.empty()) {
        std::cerr << "--standalone and --control-endpoint are mutually exclusive\n";
        return 2;
    }
    RngSeedManager::SetSeed(10);
    UbUtils::Get()->SetComponentsAttribute(configPath + "/network_attribute.txt");
    if (forceStandalone) {
        Config::SetDefault("ns3::UbMemoryManager::UseUbsimMemDev", BooleanValue(false));
        Config::SetDefault("ns3::UbMemoryManager::UseUbSimUpperDev", BooleanValue(false));
    }
    const bool standalone = controlEndpoint.empty() && !UsesExternalMemory();
    FlowTrace flowTrace;
    if (standalone) {
        flowTrace.Open(configPath);
    } else {
        LogComponentEnable("UbMemoryManager", LOG_LEVEL_ALL);
        LogComponentEnable("UbsimMemDev", LOG_LEVEL_ALL);
        LogComponentEnable("UbsimNetworkControlBridge", LOG_LEVEL_ALL);
        signal(SIGINT, SignalHandler);
        signal(SIGTERM, SignalHandler);
    }
    RunCase(configPath, standalone ? &flowTrace : nullptr);
    auto sim_wall_start = std::chrono::high_resolution_clock::now();

    if (!controlEndpoint.empty()) {
        auto& networkControl = ns3::ubsim::UbsimNetworkControlBridge::Get();
        if (!networkControl.Bind(controlEndpoint)) {
            return 2;
        }
        if (controlInitialWork) {
            networkControl.MarkWorkPending();
        }
        networkControl.Serve();
    } else {
        if (standalone) {
            Simulator::ScheduleNow(&UbTrafficGen::ScheduleNextTasks, UbTrafficGen::Get());
            Simulator::ScheduleNow(&CheckExampleProcess);
        }
        Simulator::Run();
    }
    const bool incomplete = standalone && !UbTrafficGen::Get()->IsCompleted();
    if (standalone) {
        flowTrace.Finish();
    }

    auto sim_wall_end = std::chrono::high_resolution_clock::now();
    UbUtils::Get()->Destroy();
    Simulator::Destroy();
    UbUtils::Get()->PrintTimestamp("Simulator finished!");
    auto trace_wall_start = std::chrono::high_resolution_clock::now();
    const bool parsed = UbUtils::Get()->ParseTrace();

    auto end = std::chrono::high_resolution_clock::now();
    UbUtils::Get()->PrintTimestamp("Program finished.");
    double config_wall_s = std::chrono::duration_cast<std::chrono::microseconds>(sim_wall_start - start).count() / 1e6;
    double run_wall_s = std::chrono::duration_cast<std::chrono::microseconds>(sim_wall_end - sim_wall_start).count() / 1e6;
    double trace_wall_s = std::chrono::duration_cast<std::chrono::microseconds>(end - trace_wall_start).count() / 1e6;
    double total_wall_s = std::chrono::duration_cast<std::chrono::microseconds>(end - start).count() / 1e6;
    UbUtils::Get()->PrintTimestamp("Wall-clock (config phase): " + std::to_string(config_wall_s) + " s");
    UbUtils::Get()->PrintTimestamp("Wall-clock (run phase): " + std::to_string(run_wall_s) + " s");
    UbUtils::Get()->PrintTimestamp("Wall-clock (trace phase): " + std::to_string(trace_wall_s) + " s");
    UbUtils::Get()->PrintTimestamp("Wall-clock (total): " + std::to_string(total_wall_s) + " s");
    if (incomplete) {
        std::cerr << "Simulation ended with incomplete traffic tasks.\n";
        return 1;
    }
    return standalone && !parsed ? 1 : 0;
}
