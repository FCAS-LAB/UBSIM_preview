#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
from dataclasses import dataclass, field
from typing import ClassVar, Dict, Any, Optional, List

from src.core.utils.constant import constant


@dataclass
class HostConfig:
    """
    定义物理主机配置的数据结构
    """
    ip: str
    port: int = constant.DEFAULT_HOST_PORT
    username: str = constant.DEFAULT_HOST_USERNAME
    password: str = ""

    def to_dict(self) -> Dict[str, str]:
        """
        该函数用于将主机配置转换为字典格式，用于 JSON 序列化

        :return: 包含 username 和 password 的字典
        """
        return {
            "ip": self.ip,
            "port": self.port,
            "username": self.username,
            "password": self.password
        }


@dataclass
class ChannelConfig:
    """
    定义通道配置的数据结构
    负责管理 UBSIM 链路参数，并生成 UBSIM_PORTS 环境变量片段
    """
    mode: str = constant.CHANNEL_MODE_BIND  # bind/connect
    queue_entry_bytes: int = 2048
    queue_entries: int = 8192
    link_latency: int = 100000  # 单位ps
    sync_interval: int = 100000  # 单位ps
    sync_mode: str = "required"

    _FIELD_ALIASES: ClassVar[Dict[str, str]] = {
        "queueEntryBytes": "queue_entry_bytes",
        "entrySize": "queue_entry_bytes",
        "entryBytes": "queue_entry_bytes",
        "queueEntries": "queue_entries",
        "entries": "queue_entries",
        "linkLatency": "link_latency",
        "syncInterval": "sync_interval",
        "syncMode": "sync_mode",
        "syncMethod": "sync_mode",
    }

    @classmethod
    def _normalize_keys(cls, values: Dict) -> Dict:
        normalized = {}
        for key, value in values.items():
            normalized[cls._FIELD_ALIASES.get(key, key)] = value
        return normalized


    @classmethod
    def from_dict(cls, defaults: Dict, overrides: Dict):
        """
        该函数是一个工厂方法，用于从默认配置和覆盖配置中创建 ChannelConfig 实例

        :param defaults: 全局默认配置字典
        :param overrides: 用户针对该连接的覆盖配置字典
        :return: 初始化后的 ChannelConfig 对象
        """
        # 1. 合并配置：覆盖值优先于默认值，兼容历史 camelCase 配置。
        merged = cls._normalize_keys(defaults)
        merged.update(cls._normalize_keys(overrides))

        # 2. 提取类中定义的标准字段
        known_fields = cls.__annotations__.keys()
        init_kwargs = {k: merged[k] for k in known_fields if k in merged}

        # 3. 实例化对象
        obj = cls(**init_kwargs)
        return obj

    def to_dict(self, unique_name: str) -> Dict[str, Any]:
        """
        该函数用于导出为 Topology JSON 所需的格式

        :param unique_name: 系统生成的唯一通道名称 (用于 JSON 标识)
        :return: 包含完整通道参数的字典
        """
        base = {
            "name": unique_name,
            "mode": self.mode,
            "queue_entry_bytes": self.queue_entry_bytes,
            "queue_entries": self.queue_entries,
            "link_latency": self.link_latency,
            "sync_interval": self.sync_interval,
            "sync_mode": self.sync_mode
        }
        return base

    def format_port_config(self, socket_path: str, port_num: int, force_mode: str = None) -> str:
        """
        该函数用于生成 UBSIM_PORTS 环境变量的单项配置字符串
        格式示例: name=mem-0,endpoint=ipc://mode...,=bind,...

        :param socket_path: IPC socket 文件的完整路径 (两端必须一致)
        :param port_num: 该端点的端口号，用于生成 name=mem-{port}
        :param force_mode: (可选) 强制指定模式 (bind 或 connect)
        :return: 拼接好的配置字符串，各项之间用逗号分隔
        """
        # name 根据端口号动态生成: mem-{port}
        dynamic_name = f"{constant.PORT_NAME_PREFIX}{port_num}"
        endpoint_url = f"ipc://{socket_path}"
        current_mode = force_mode if force_mode else self.mode

        # 1. 组装基础 KV 对
        params = [
            f"name={dynamic_name}",
            f"endpoint={endpoint_url}",
            f"mode={current_mode}",
            f"queueEntryBytes={self.queue_entry_bytes}",
            f"queueEntries={self.queue_entries}",
            f"linkLatency={self.link_latency}",
            f"syncInterval={self.sync_interval}",
            f"syncMode={self.sync_mode}"
        ]

        return ",".join(params)


@dataclass
class SimInfo:
    ip: Optional[str] = None  # 用于存储IP地址
    port: Optional[int] = None  # 用于存储端口号
    username: Optional[str] = None  # 用于存储用户名
    password: Optional[str] = None  # 用于存储密码
    name: Optional[str] = None  # 用于存储名称
    binary: Optional[str] = None  # 用于存储仿真器文件路径
    binary_args: Optional[List[str]] = None  # 用于存储仿真器的参数
    is_master: Optional[bool] = None  # 用于标识是否为主仿真器
    log_to_console: Optional[bool] = None  # 用于标识日志是否输出到控制台
    env: Optional[dict] = None  # 用于存储仿真器需要用到的环境变量
    role: Optional[str] = None  # 用于GM/GW等上层调度识别仿真器角色
    control: Optional[dict] = None  # GM/GW 控制面配置。


@dataclass
class SimulatorsConfig:
    simulator_instances: List[SimInfo] = field(default_factory=list)
    gm_gw: Dict[str, Any] = field(default_factory=dict)

    def append_simulator_instance(self, instance: SimInfo):
        self.simulator_instances.append(instance)
