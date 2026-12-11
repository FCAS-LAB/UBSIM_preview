#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
import uuid
import os
from typing import Dict, List, Optional, Any

from src.core.config_manager.config_loader import ConfigFileLoader
from src.core.config_manager.config_validator import ConfigValidator
from src.core.config_manager.config_models import HostConfig, SimInfo
from src.core.config_manager.config_models import ChannelConfig
from src.core.config_manager.config_models import SimulatorsConfig
from src.core.config_manager.socket_manager import SocketManager
from src.core.utils.constant import constant
from src.core.utils.logger import get_logger

logger = get_logger("config_compiler")


class ConfigCompiler:
    """
    配置编译器（门面），负责协调配置加载、验证、编译和socket管理

    职责：
    1. 加载配置文件
    2. 验证配置合法性
    3. 编译各配置层（主机、实例、拓扑）
    4. 生成带环境变量的最终输出
    5. 管理socket临时目录生命周期

    内部委托给专门组件：SocketManager
    """

    def __init__(self, input_file: str):
        """
        初始化编译器

        :param input_file: 用户配置文件路径
        """
        self.loader = ConfigFileLoader(input_file)
        self.validator = ConfigValidator()
        self.socket_manager = SocketManager()

        self.config: Optional[dict] = None
        self.defaults: Optional[dict] = None
        self.output_data: Optional[SimulatorsConfig] = None

    def cleanup(self) -> None:
        """
        清理socket临时目录

        :return: None
        :raises: RuntimeError: 清理失败时抛出
        """
        self.socket_manager.cleanup()

    def compile(self) -> SimulatorsConfig:
        """
        执行完整的配置编译流程

        :return: 编译后的SimulatorsConfig对象
        :raises: 配置加载、验证或编译错误
        """
        logger.info(f"Compiling configuration from {self.loader.config_path}...")

        # 1. 加载和验证配置
        self.config = self.loader.load()
        self.defaults = self.config.get("global_defaults", {})

        # 2.Socket目录配置和创建
        base_socket_dir = self.defaults.get("socket_tmp_dir", str(constant.DEFAULT_SOCKET_DIR))
        socket_dir = self.socket_manager.create_socket_subdir(base_socket_dir)
        logger.info(f"Socket Directory: {socket_dir}")

        # 3. 验证配置
        self.validator.validate(self.config)

        # 4. 编译各配置层
        hosts_info = self._create_host_config(self.config, self.defaults)
        sim_instances, port_configs = self._compile_instances(self.config, hosts_info)
        port_configs = self._compile_topology(
            self.config.get("connections", []),
            self.defaults,
            self.config.get("simulators", {}),
            port_configs
        )

        # 5. 生成最终输出
        self.output_data = self._generate_output(sim_instances, port_configs)

        logger.info(f"Configuration compiled successfully: {len(self.output_data.simulator_instances)} instances")
        return self.output_data

    def _create_host_config(self, config: Dict[str, Any], defaults: Dict) -> Dict[str, HostConfig]:
        """
        编译主机配置

        :param config: 用户配置字典
        :param defaults: 全局默认配置
        :return: 主机配置字典 {alias: HostConfig}
        """
        hosts_map = config.get("hosts", {})
        default_port = defaults.get("host_port", constant.DEFAULT_HOST_PORT)
        default_user = defaults.get("username", constant.DEFAULT_HOST_USERNAME)
        default_pass = defaults.get("password", constant.DEFAULT_HOST_PASSWORD)

        hosts_info: Dict[str, HostConfig] = {}
        seen_ips = set()

        for alias, details in hosts_map.items():
            ip = details.get("ip")
            if ip in seen_ips:
                logger.warning(f"Warning: Duplicate IP address detected: {ip}")
            seen_ips.add(ip)

            host_obj = HostConfig(
                ip=ip,
                port=details.get("port", default_port),
                username=details.get("username", default_user),
                password=details.get("password", default_pass)
            )
            hosts_info[alias] = host_obj

        return hosts_info

    def _compile_instances(self, config: Dict[str, Any], hosts_info: Dict[str, HostConfig]) -> tuple:
        """
        编译仿真器实例配置

        :param config: 用户配置字典
        :param hosts_info: 主机信息字典
        :return: (sim_instances, port_configs) 元组
        """
        sims = config.get("simulators", {})
        global_log_setting = self.defaults.get("log_to_console", False)

        sim_instances: Dict[str, SimInfo] = {}
        port_configs: Dict[str, List[str]] = {}

        for sim_name, details in sims.items():
            host_alias = details.get("host")
            cur_hosts_info = hosts_info[host_alias]

            if not isinstance(details.get("args", ""), str):
                raise ValueError("args must be string")

            sim_obj = SimInfo(
                name=sim_name,
                binary=details.get("binary", ""),
                binary_args=str.split(details.get("args", ""), " "),
                ip=cur_hosts_info.ip,
                port=cur_hosts_info.port,
                username=cur_hosts_info.username,
                password=cur_hosts_info.password,
                is_master=details.get("is_master", False),
                log_to_console=details.get("log_to_console", global_log_setting),
                env=details.get("env", {}),
                role=details.get("role"),
                control=details.get("control", {})
            )

            sim_instances[sim_name] = sim_obj
            port_configs[sim_name] = []

        return sim_instances, port_configs

    def _compile_topology(
        self,
        connections: List,
        defaults: Dict[str, Any],
        simulators_config: Dict[str, Any],
        port_configs: Dict[str, List[str]]
    ) -> Dict[str, List[str]]:
        """
        编译拓扑连接配置，生成端口配置

        :param connections: 连接配置列表
        :param defaults: 全局默认配置
        :param simulators_config: 仿真器配置字典
        :param port_configs: 端口配置字典（传入并更新）
        :return: 更新后的端口配置字典
        """
        for idx, link in enumerate(connections):
            if len(link) < 4:
                logger.warning(f"Connection entry #{idx} is incomplete (needs 4 args), skipping.")
                continue

            sim_a, port_a, sim_b, port_b = link[0], link[1], link[2], link[3]
            overrides = link[4] if len(link) > 4 else {}

            # 验证仿真器引用
            if sim_a not in simulators_config:
                raise ValueError(f"Connection #{idx}: Unknown simulator '{sim_a}'")
            if sim_b not in simulators_config:
                raise ValueError(f"Connection #{idx}: Unknown simulator '{sim_b}'")

            unique_channel_name = str(uuid.uuid4())[:12]
            channel_obj = ChannelConfig.from_dict(defaults, overrides)
            socket_path = os.path.join(self.socket_manager.get_socket_dir(), f"{unique_channel_name}{constant.SOCKET_FILE_SUFFIX}")

            self._validate_socket_path(socket_path)

            # 生成端口配置字符串
            port_str_a = channel_obj.format_port_config(
                socket_path=socket_path, port_num=port_a, force_mode=constant.CHANNEL_MODE_BIND
            )
            port_str_b = channel_obj.format_port_config(
                socket_path=socket_path, port_num=port_b, force_mode=constant.CHANNEL_MODE_CONNECT
            )

            # 注入端口配置
            port_configs[sim_a].append(port_str_a)
            port_configs[sim_b].append(port_str_b)

        return port_configs

    def _validate_socket_path(self, socket_path: str) -> None:
        """
        校验socket路径长度

        :param socket_path: socket文件路径
        :raises: ValueError: 路径过长时抛出
        """
        current_byte_len = len(socket_path.encode('utf-8'))
        if current_byte_len > constant.MAX_SOCKET_PATH_LEN:
            raise ValueError(
                f"Unix domain socket path length ({current_byte_len} bytes) "
                f"exceeds {constant.MAX_SOCKET_PATH_LEN} bytes.\n"
                f"Path: {socket_path}\n"
                f"Please configure a shorter base socket directory."
            )

    def _generate_output(self, sim_instances: Dict[str, SimInfo], port_configs: Dict[str, List[str]]) -> SimulatorsConfig:
        """
        生成最终输出，合并环境变量

        :param sim_instances: 仿真器实例字典
        :param port_configs: 端口配置字典
        :return: SimulatorsConfig对象
        """
        output_data = SimulatorsConfig(gm_gw=self.config.get("gm_gw", {}))

        for sim_name, sim_obj in sim_instances.items():
            port_list = port_configs.get(sim_name, [])
            if port_list:
                ubsim_ports_val = "|".join(port_list)
                current_env = sim_obj.env if sim_obj.env else {}
                env_val = {**current_env, constant.SIM_ENV_KEY: ubsim_ports_val}
                sim_obj.env = env_val

            output_data.append_simulator_instance(sim_obj)

        return output_data

    @property
    def socket_dir(self) -> str:
        """
        获取socket目录路径（向后兼容属性）

        :return: socket目录路径
        """
        return self.socket_manager.get_socket_dir()
