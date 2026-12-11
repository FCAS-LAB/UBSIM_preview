#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
RamulatorParser 模块 - RAMULATOR 组件解析器

解析 RAMULATOR 产生的统计文件：
1. 统计输出 (最终指标): ramulator 输出统计
   格式: 指标名 数值 单位

路径说明：
- 实时指标: ramulator 无实时指标功能，返回 None
- 最终指标: 从日志中提取 config 路径
"""

import os
import re
from typing import Dict, List, Optional

from src.core.analyzer.parsers.base_parser import BaseParser
from src.core.utils.logger import get_logger

logger = get_logger("ramulator_parser")


class RamulatorParser(BaseParser):
    """
    RAMULATOR 组件解析器。

    解析 RAMULATOR 的输出统计文件。
    """

    # 组件名称
    COMPONENT_NAME = "ramulator"

    # 正则模式：从日志行提取配置路径
    CONFIG_PATH_PATTERN = re.compile(r"config:\s*(\S+\.yaml)")

    def __init__(self, stats_file: str = None, sim_id: str = None):
        """
        初始化 RAMULATOR 解析器。

        :param stats_file: 主日志文件路径（如 ramulator.stats.log）
        :param sim_id: 组件实例名称（如 ramulator-0）
        """
        self._stats_file = stats_file
        self._sim_id = sim_id or self.COMPONENT_NAME

        # 调用父类初始化（自动提取路径 A/B）
        super().__init__(stats_file=stats_file, sim_id=self._sim_id)

    @property
    def component_name(self) -> str:
        """获取组件名称。"""
        return self.COMPONENT_NAME

    def extract_realtime_path(self, log_line: str) -> Optional[str]:
        """
        提取实时指标目录路径。

        RAMULATOR 无实时指标功能，返回 None。

        :param log_line: 日志行内容
        :return: None
        """
        # RAMULATOR 不支持实时指标
        return None

    def extract_final_path(self, log_line: str) -> Optional[str]:
        """
        从日志行提取最终指标目录路径。

        匹配 "config: /path/to/config.yaml" 格式。

        :param log_line: 日志行内容
        :return: config.yaml 所在目录路径
        """
        match = self.CONFIG_PATH_PATTERN.search(log_line)
        if match:
            config_path = match.group(1).strip()
            return os.path.dirname(config_path)
        return None

    def parse_final(self) -> List[Dict]:
        """
        解析最终指标。

        RAMULATOR 暂不支持最终指标解析，返回空列表。

        :return: 空列表
        """
        return []

    def get_supported_metrics(self) -> List[str]:
        """
        获取该 Parser 支持的指标名称列表。

        :return: 指标名称列表
        """
        return [
            "ramulator.cycles",
            "ramulator.bw_read",
            "ramulator.bw_write",
            "ramulator.latency_avg",
        ]
