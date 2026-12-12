// SPDX-License-Identifier: GPL-2.0-only
#include "ns3/ub-utils.h"
#include "ns3/ubsim-network-control.h"

#include <adapter/logging/logger.h>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <signal.h>
#include <sstream>
#include <vector>

using namespace utils;

void SignalHandler(int signum)
{
    (void)signum;
    ::ubsim::LogStatsCompleted("ns3-ub");
    exit(0);
}

void CheckExampleProcess()
{
    double sim_time_us = Simulator::Now().GetMicroSeconds();
    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm_buf{};
    localtime_r(&t, &tm_buf);
    double val = sim_time_us;
    const char* unit = " us";
    int precision = 0;
    if (sim_time_us >= 1e6) {
        val = sim_time_us / 1e6;
        unit = " s";
        precision = 6;
    } else if (sim_time_us >= 1e3) {
        val = sim_time_us / 1e3;
        unit = " ms";
        precision = 3;
    }
    std::ostringstream oss;
    oss.setf(std::ios::fixed);
    oss << "[" << std::put_time(&tm_buf, "%H:%M:%S") << "] "
        << "Simulation time progress: " << std::setprecision(precision) << val << unit;
    std::cout << "\r" << oss.str() << std::flush;
    if (!UbTrafficGen::Get()->IsCompleted()) {
        Simulator::Schedule(NanoSeconds(500), &CheckExampleProcess);
        return;
    }
    std::cout << std::endl;
    Simulator::Stop();
}

void RunCase(const string& configPath)
{
    RngSeedManager::SetSeed(10);
    string LoadConfigFilePath = configPath + "/network_attribute.txt";
    UbUtils::Get()->SetComponentsAttribute(LoadConfigFilePath);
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

    BooleanValue gFaultEnable;
    UbUtils::Get()->g_fault_enable.GetValue(gFaultEnable);
    if (gFaultEnable.Get()) {
        string FaultConfigFile = configPath + "/fault.csv";
        UbUtils::Get()->InitFaultMoudle(FaultConfigFile);
    }

    UbUtils::Get()->PrintTimestamp("Start Client.");
    for (auto& record : trafficData) {
        auto node = NodeList::GetNode(record.sourceNode);
        if (node->GetNApplications() == 0) {
            Ptr<UbApp> client = CreateObject<UbApp>();
            node->AddApplication(client);
            UbUtils::Get()->ClientTraceConnect(record.sourceNode);
        }
        UbTrafficGen::Get()->AddTask(record);
        Ptr<ns3::UbApp> client = DynamicCast<ns3::UbApp>(node->GetApplication(0));
        client->GetTpnConn(retConnectionManager.GetConnectionManagerByNode(record.sourceNode));
    }
}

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
        if (arg.rfind("--control-endpoint=", 0) == 0 || arg == "--control-initial-work") {
            continue;
        }
        queryArgv.push_back(argv[i]);
    }
    if (UbUtils::Get()->QueryAttributeInfor(static_cast<int>(queryArgv.size()), queryArgv.data())) {
        return 0;
    }

    signal(SIGINT, SignalHandler);
    signal(SIGTERM, SignalHandler);

    auto start = std::chrono::high_resolution_clock::now();
    Time::SetResolution(Time::PS);
    ns3::LogComponentEnableAll(LOG_PREFIX_TIME);

    LogComponentEnable("UbMemoryManager", LOG_LEVEL_ALL);
    LogComponentEnable("UbsimMemDev", LOG_LEVEL_ALL);
    LogComponentEnable("UbsimNetworkControlBridge", LOG_LEVEL_ALL);

    string configPath = "scratch/2nodes_single-tp";
    string controlEndpoint;
    bool controlInitialWork = false;
    for (int i = 1; i < argc; ++i) {
        string arg = string(argv[i]);
        if (arg == "--control-endpoint" && i + 1 < argc) {
            controlEndpoint = string(argv[++i]);
        } else if (arg.rfind("--control-endpoint=", 0) == 0) {
            controlEndpoint = arg.substr(string("--control-endpoint=").size());
        } else if (arg == "--control-initial-work") {
            controlInitialWork = true;
        } else if (!arg.empty() && arg[0] != '-') {
            configPath = arg;
        }
    }

    string runCase = "Run case: " + configPath;
    ::ubsim::LogStatsInfo("ns3-ub", "{}", runCase);
    UbUtils::Get()->PrintTimestamp(runCase);
    RunCase(configPath);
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
        Simulator::Run();
    }

    auto sim_wall_end = std::chrono::high_resolution_clock::now();
    UbUtils::Get()->Destroy();
    Simulator::Destroy();
    UbUtils::Get()->PrintTimestamp("Simulator finished!");
    auto trace_wall_start = std::chrono::high_resolution_clock::now();
    UbUtils::Get()->ParseTrace();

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
    return 0;
}
