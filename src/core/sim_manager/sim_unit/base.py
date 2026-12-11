#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
仿真器基础模块
"""
from abc import ABC, abstractmethod
from pathlib import Path

from src.core.config_manager.config_models import SimInfo
from src.core.utils.logger import get_logger, DynamicAdapter

logger = get_logger("sim_unit")



class SimUnit(ABC):
    def __init__(self, sim_info: SimInfo, stdout_path: Path, stderr_path: Path, stats_path: Path = None):
        """
        初始化
        :param sim_info: 仿真器信息
        :param stdout_path: 标准文件输出路径
        :param stderr_path: 异常文件输出路径
        :param stats_path: 统计日志文件输出路径
        """
        self.sim_info = sim_info
        self.stdout_path = stdout_path
        self.stderr_path = stderr_path
        self.stats_path = stats_path
        prefix = f"[Unit-{self.sim_info.name}]"
        self.logger = DynamicAdapter(logger, {"prefix": prefix})

    @abstractmethod
    def is_alive(self):
        """
        仿真器进程是否还存在
        :return:
        """
        pass

    @abstractmethod
    def start(self):
        """
        启动仿真器进程，同时开始仿真
        :return:
        """
        pass

    @abstractmethod
    def kill(self):
        """
        强制杀死仿真器进程
        :return:
        """
        pass

    @abstractmethod
    def terminate(self):
        """
        温和杀死仿真器进程
        :return:
        """
        pass

    @abstractmethod
    def cleanup(self):
        """
        结束后的清理动作，如关闭屏显进程等
        :return:
        """
        pass

    def is_master(self):
        """
        是否为主仿真器
        :return:
        """
        return self.sim_info.is_master
