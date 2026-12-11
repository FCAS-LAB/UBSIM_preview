/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#include "ummu_decoder.h"

#include <iostream>
#include <cstring>
#include <cstdlib>
#include <cerrno>
#include <getopt.h>

using namespace ubsim;

void printUsage(const char *prog)
{
    std::cout << "Usage: " << prog << " [options]\n"
              << "Options:\n"
              << "  --node-id=N       Node ID (default: 0)\n"
              << "  --help            Show this help message\n";
}

int main(int argc, char *argv[])
{
    uint32_t node_id = 0;

    // Parse command line arguments
    static struct option long_options[] = {
        {"node-id", required_argument, nullptr, 'n'}, {"help", no_argument, nullptr, 'h'}, {nullptr, 0, nullptr, 0}};

    int opt;
    int option_index = 0;
    while ((opt = getopt_long(argc, argv, "n:h", long_options, &option_index)) != -1) {
        switch (opt) {
            case 'n': {
                // 使用strtoul进行安全的数字转换
                char *end = nullptr;
                errno = 0;
                unsigned long val = strtoul(optarg, &end, 10);
                if (*end != '\0' || errno == EINVAL || errno == ERANGE) {
                    std::cerr << "Invalid node-id format: " << optarg << std::endl;
                    return 1;
                }
                node_id = static_cast<uint32_t>(val);
                break;
            }
            case 'h':
                printUsage(argv[0]);
                return 0;
            default:
                printUsage(argv[0]);
                return 1;
        }
    }

    std::cout << "UMMU-Decoder starting..." << std::endl;
    std::cout << "  Node ID: " << node_id << std::endl;

    // Create UMMU-Decoder instance
    auto ummu_decoder = std::make_unique<UmmuDecoder>(node_id);

    // 初始化MemPort，若为配置会跳过
    // mem-0 => Gem5
    // mem-1 => GA
    // mem-2 => Ramulator2
    // mem-3 => Ns3-UB
    if (!ummu_decoder->init("mem-0", "mem-1", "mem-2", "mem-3")) {
        std::cerr << "ERROR: UMMU-Decoder initialization failed!" << std::endl;
        return 1;
    }

    std::cout << "UMMU-Decoder initialized successfully, entering message loop..." << std::endl;

    // Main message loop
    while (!ummu_decoder->shouldExit()) {
        // Poll all ports and handle messages
        ummu_decoder->pollAllPorts();
    }

    std::cout << "UMMU-Decoder received exit signal, shutting down..." << std::endl;
    return 0;
}
