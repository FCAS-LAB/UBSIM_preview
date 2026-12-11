#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.

import ipaddress
from typing import Dict, Any, List

from src.core.utils.logger import get_logger
from src.core.utils.constant import constant

logger = get_logger("config_validator")


class ConfigValidator:
    """
    配置验证器类
    
    该类用于验证用户配置的合法性和完整性，包括IP地址、主机引用、
    环境变量、拓扑连接和全局参数的校验。
    """

    def validate(self, config: Dict[str, Any]) -> None:
        """
        验证配置字典的完整性和合法性
        
        该方法是配置验证的主入口，依次调用各个子验证方法进行检查。
        如果发现任何验证错误，将抛出ValueError异常。
        
        :param config: 包含配置信息的字典
        :raises ValueError: 当配置验证失败时抛出
        """
        hosts_map = config.get("hosts", {})
        sims = config.get("simulators", {})
        connections = config.get("connections", [])
        defaults = config.get("global_defaults", {})
        gm_gw = config.get("gm_gw", {})

        self._validate_ips(hosts_map)
        self._validate_host_refs(sims, hosts_map)
        self._validate_env_vars(sims)
        self._validate_topology(connections, sims)
        self._validate_global_params(defaults)
        self._validate_gm_gw(gm_gw, sims)

        logger.info("Configuration validation passed.")

    def _validate_ips(self, hosts_map: Dict) -> None:
        """
        校验主机IP地址格式
        
        遍历所有主机的IP地址，使用ipaddress模块验证其格式是否正确。
        当IP为空时表示本地启动，跳过验证。
        
        :param hosts_map: 主机别名到配置信息的映射字典
        :raises ValueError: 当IP地址格式无效时抛出
        """
        for alias, details in hosts_map.items():
            if not details["ip"]:
                continue
            
            try:
                ipaddress.ip_address(details["ip"])
            except ValueError as e:
                raise ValueError(
                    f"Validation Error: Invalid IP address format '{details['ip']}' for host alias '{alias}'."
                ) from e

    def _validate_host_refs(self, sims: Dict, hosts_map: Dict) -> None:
        """
        校验仿真器对主机的引用完整性
        
        检查每个仿真器配置中的host字段是否存在，并确保引用的主机别名
        在hosts_map中已定义。
        
        :param sims: 仿真器名称到配置信息的映射字典
        :param hosts_map: 主机别名到配置信息的映射字典
        :raises ValueError: 当host字段缺失或引用的主机别名未定义时抛出
        """
        for sim_name, details in sims.items():
            host_alias = details.get("host")
            
            if not host_alias:
                raise ValueError(
                    f"Validation Error: Simulator '{sim_name}' is missing 'host' field."
                )
            
            if host_alias not in hosts_map:
                raise ValueError(
                    f"Validation Error: Simulator '{sim_name}' refers to undefined host alias: '{host_alias}'."
                )

    def _validate_env_vars(self, sims: Dict) -> None:
        """
        校验环境变量配置的合法性
        
        验证每个仿真器的环境变量配置，包括：
        - 键必须为非空字符串
        - 键不能包含冒号(:)
        - 键不能与保留的SIM_ENV_KEY相同
        - 值不能为None或空字符串
        - 所有值会被转换为字符串类型
        
        :param sims: 仿真器名称到配置信息的映射字典
        :raises ValueError: 当环境变量配置不合法时抛出
        """
        for sim_name, details in sims.items():
            env_vars = details.get("env")
            
            if not env_vars or not isinstance(env_vars, dict):
                if env_vars is not None and not isinstance(env_vars, dict):
                    raise ValueError(
                        f"Validation Error: 'env' for '{sim_name}' must be a dict."
                    )
                continue

            sanitized_env = {}

            for key, val in env_vars.items():
                if not isinstance(key, str) or not key.strip():
                    raise ValueError(
                        f"Validation Error: Invalid or empty env key in '{sim_name}'."
                    )

                if ":" in key:
                    raise ValueError(
                        f"Validation Error: Env key '{key}' in '{sim_name}' contains illegal ':'."
                    )

                if key == constant.SIM_ENV_KEY:
                    raise ValueError(
                        f"Validation Error: '{constant.SIM_ENV_KEY}' is reserved in '{sim_name}'."
                    )

                if val is None or (isinstance(val, str) and not val.strip()):
                    raise ValueError(
                        f"Validation Error: Env key '{key}' in '{sim_name}' has an empty value."
                    )

                sanitized_env[key] = str(val)

            details["env"] = sanitized_env

    def _validate_topology(self, connections: List, sims: Dict) -> None:
        """
        校验拓扑连接的完整性与端口合法性
        
        验证每个连接配置，包括：
        - 连接必须包含至少4个元素 [SimA, PortA, SimB, PortB]
        - 引用的仿真器必须在sims中定义
        - 端口号必须为非负整数
        - 不允许自环连接
        
        :param connections: 连接列表，每个连接为 [SimA, PortA, SimB, PortB, ...] 格式
        :param sims: 仿真器名称到配置信息的映射字典
        :raises ValueError: 当连接配置不合法时抛出
        """
        for idx, link in enumerate(connections):
            if len(link) < 4:
                logger.warning(
                    f"Warning: Connection entry #{idx} is incomplete (needs 4 args), skipping."
                )
                continue

            sim_a, port_a, sim_b, port_b = link[0], link[1], link[2], link[3]

            if sim_a not in sims:
                raise ValueError(
                    f"Validation Error: Connection refers to unknown simulator '{sim_a}'."
                )
            
            if sim_b not in sims:
                raise ValueError(
                    f"Validation Error: Connection refers to unknown simulator '{sim_b}'."
                )

            if not isinstance(port_a, int) or port_a < 0:
                raise ValueError(
                    f"Validation Error: Port A must be a non-negative integer. Link: {link}"
                )
            
            if not isinstance(port_b, int) or port_b < 0:
                raise ValueError(
                    f"Validation Error: Port B must be a non-negative integer. Link: {link}"
                )

            if sim_a == sim_b:
                raise ValueError(
                    f"Validation Error: Self-loop detected for simulator '{sim_a}'."
                )

    def _validate_global_params(self, defaults: Dict) -> None:
        """
        校验全局默认参数的数值合规性
        
        验证全局参数中的数值字段是否为正数（可以是整数或浮点数）。
        需要验证的字段包括：
        - queue_entry_bytes
        - queue_entries
        - link_latency
        - sync_interval
        
        :param defaults: 全局默认配置字典
        :raises ValueError: 当数值参数不符合要求时抛出
        """
        numeric_fields = [
            "queue_entry_bytes",
            "queue_entries",
            "link_latency",
            "sync_interval"
        ]
        
        for key in numeric_fields:
            if key in defaults:
                val = defaults[key]
                if not isinstance(val, (int, float)) or val <= 0:
                    raise ValueError(
                        f"Validation Error: Global default \'{key}\' must be a positive number."
                    )

    def _validate_gm_gw(self, gm_gw: Dict, sims: Dict) -> None:
        """
        校验 GM/GW 按需同步配置的基础结构。
        """
        if not gm_gw:
            return
        if not isinstance(gm_gw, dict):
            raise ValueError("Validation Error: 'gm_gw' must be a dict.")

        enabled = gm_gw.get("enabled", False)
        if not isinstance(enabled, bool):
            raise ValueError("Validation Error: 'gm_gw.enabled' must be a boolean.")
        if not enabled:
            return

        start_sequence = gm_gw.get("start_sequence", [])
        if start_sequence:
            if not isinstance(start_sequence, list):
                raise ValueError("Validation Error: 'gm_gw.start_sequence' must be a list.")
            unknown = [name for name in start_sequence if name not in sims]
            if unknown:
                raise ValueError(
                    f"Validation Error: gm_gw.start_sequence refers to unknown simulator(s): {unknown}."
                )

        for key in ("gem5_control", "network_control"):
            section = gm_gw.get(key, {})
            if section and not isinstance(section, dict):
                raise ValueError(f"Validation Error: 'gm_gw.{key}' must be a dict.")
