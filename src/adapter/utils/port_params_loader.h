/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 */

#ifndef UBSIM_UTILS_PORT_PARAMS_LOADER_H_
#define UBSIM_UTILS_PORT_PARAMS_LOADER_H_

#include <cstddef>
#include <string>

#include <adapter/port/base_port.h>

namespace ubsim {

/**
 * @brief 端口参数加载器，负责从环境变量反序列化运行配置。
 *
 * @details
 * UBSIM manager 会将端口参数编码到 UBSIM_PORTS；该类在 simulator 进程内
 * 解析指定端口条目并填充 PortParams，作为端口初始化输入。
 */
class PortParamsLoader {
public:
    /**
     * @brief 从 UBSIM_PORTS 环境变量解析指定端口参数。
     * @param portName 逻辑端口名。
     * @param out 返回解析结果。
     * @return true 表示找到且成功解析；false 表示未命中或格式非法。
     */
    bool loadFromEnv(const std::string& portName, PortParams* out, char specSeparator = '|') const;
};

}  // namespace ubsim

#endif  // UBSIM_UTILS_PORT_PARAMS_LOADER_H_
