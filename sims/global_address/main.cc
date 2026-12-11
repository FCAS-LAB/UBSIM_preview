/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include <iostream>
#include <memory>
#include <cstring>
#include <csignal>
#include <thread>
#include <chrono>
#include <adapter/port/memory_port.h>
#include <adapter/utils/port_params_loader.h>
#include "global_address_adapter.h"

using namespace ubsim;

std::unique_ptr<GlobalAddressAdapter> g_adapter;

// 运行时标志，用于控制主循环退出
volatile bool g_running = true;

// Signal handler for graceful shutdown
void signal_handler(int signum)
{
    std::cout << "\n[GA] Received signal " << signum << ", shutting down..." << std::endl;
    g_running = false;
    if (g_adapter) {
        g_adapter.reset();
    }
}

void print_usage(const char *prog)
{
    std::cout << "Usage: " << prog << " [options]" << std::endl;
    std::cout << "Options:" << std::endl;
    std::cout << "  --nodes=<num>       Number of nodes and ports (default: 2)" << std::endl;
    std::cout << "  --capacity=<bytes>  Memory capacity per node (default: 1GB)" << std::endl;
    std::cout << "  --threshold=<val>   Memory usage threshold (default: 0.8)" << std::endl;
    std::cout << "  --latency=<ps>      Access latency in picoseconds (default: 1000)" << std::endl;
    std::cout << "  -h, --help          Show this help message" << std::endl;
}

/**
 * @brief 解析命令行参数并更新配置
 *
 * @param argc 命令行参数个数
 * @param argv 命令行参数数组
 * @param num_nodes 输出：节点数量
 * @param node_capacity 输出：每个节点的内存容量
 * @param threshold 输出：内存使用阈值
 * @param access_latency 输出：访问延迟(皮秒)
 * @return 解析成功返回0，失败返回1
 */
int parseCommandLineArgs(int argc, char *argv[], uint32_t &num_nodes, uint64_t &node_capacity,
                         float &threshold, uint64_t &access_latency)
{
    for (int i = 1; i < argc; ++i) {
        try {
            if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
                print_usage(argv[0]);
                return 0;
            } else if (strncmp(argv[i], "--nodes=", 8) == 0) {
                num_nodes = std::stoul(argv[i] + 8);
            } else if (strncmp(argv[i], "--capacity=", 11) == 0) {
                node_capacity = std::stoull(argv[i] + 11);
            } else if (strncmp(argv[i], "--threshold=", 12) == 0) {
                threshold = std::stof(argv[i] + 12);
            } else if (strncmp(argv[i], "--latency=", 10) == 0) {
                access_latency = std::stoull(argv[i] + 10);
            } else {
                std::cerr << "Unknown option: " << argv[i] << std::endl;
                print_usage(argv[0]);
                return 1;
            }
        } catch (const std::invalid_argument &e) {
            std::cerr << "Invalid argument: " << argv[i] << " (" << e.what() << ")" << std::endl;
            print_usage(argv[0]);
            return 1;
        } catch (const std::out_of_range &e) {
            std::cerr << "Argument out of range: " << argv[i] << " (" << e.what() << ")" << std::endl;
            print_usage(argv[0]);
            return 1;
        }
    }
    return 0;
}

/**
 * @brief 打印当前配置信息
 *
 * @param num_nodes 节点数量
 * @param node_capacity 节点内存容量
 * @param threshold 内存使用阈值
 * @param access_latency 访问延迟
 */
void printConfiguration(uint32_t num_nodes, uint64_t node_capacity, float threshold, uint64_t access_latency)
{
    std::cout << "====== GA Adapter Starting ======" << std::endl;
    std::cout << "Configuration:" << std::endl;
    std::cout << "  Nodes:        " << num_nodes << std::endl;
    std::cout << "  Capacity:     " << node_capacity << " bytes (" << (node_capacity / (1024 * 1024)) << " MB)"
              << std::endl;
    std::cout << "  Threshold:    " << threshold << std::endl;
    std::cout << "  Latency:      " << access_latency << " ps" << std::endl;
    std::cout << "----------------------------------------" << std::endl;

    // 打印环境变量信息
    const char *ubsim_ports = std::getenv("UBSIM_PORTS");
    std::cout << "  UBSIM_PORTS:  " << (ubsim_ports ? ubsim_ports : "(not set)") << std::endl;
    std::cout << "========================================" << std::endl;
}

/**
 * @brief 运行消息处理主循环
 *
 * @param adapter GA适配器实例
 */
void runMessageLoop(GlobalAddressAdapter &adapter)
{
    std::cout << "[GA] Starting message processing loop..." << std::endl;

    // Main loop: continuously process messages
    while (g_running) {
        // Process messages from MemPort (receive and handle)
        adapter.processMessages();

        // Small delay to prevent busy spinning
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }

    std::cout << "[GA] Exiting..." << std::endl;
}

int main(int argc, char *argv[])
{
    // Register signal handlers
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    // Default configuration
    uint32_t num_nodes = 2;
    uint64_t node_capacity = 1024ULL * 1024 * 1024;  // 1GB
    float threshold = 0.8f;
    uint64_t access_latency = 1000;  // 默认 1ns 延迟

    // Parse command line arguments
    int parse_result = parseCommandLineArgs(argc, argv, num_nodes, node_capacity, threshold, access_latency);
    if (parse_result != 0) {
        return parse_result;
    }

    // 打印配置信息
    printConfiguration(num_nodes, node_capacity, threshold, access_latency);

    // Create and initialize GA adapter
    g_adapter = std::make_unique<GlobalAddressAdapter>();
    if (!g_adapter->init(num_nodes, node_capacity, threshold)) {
        std::cerr << "Failed to initialize GA adapter" << std::endl;
        return 1;
    }

    // 设置访问延迟
    g_adapter->setAccessLatency(access_latency);

    // 运行消息处理主循环
    runMessageLoop(*g_adapter);

    return 0;
}
