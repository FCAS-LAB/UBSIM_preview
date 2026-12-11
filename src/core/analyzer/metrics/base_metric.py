#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
BaseMetric 模块 - 指标基类定义
"""

from abc import ABC, abstractmethod
from dataclasses import dataclass
from decimal import Decimal
from typing import List, Optional


@dataclass
class MetricResult:
    """
    指标计算结果数据类。
    """
    name: str
    value: float
    unit: str
    start_time: str
    end_time: str
    sim_id: str


class BaseMetric(ABC):
    """
    指标抽象基类，所有自定义指标都需要继承此类。
    """

    @abstractmethod
    def metric_value(self, data: list[dict], start_ts: Decimal, end_ts: Decimal) -> List[MetricResult]:
        """
        计算指标值。

        :param data: 解析后的日志数据列表
        :param start_ts: 起始时间戳（单位与仿真器中的时间单位保持一致）
        :param end_ts: 结束时间戳（单位与仿真器中的时间单位保持一致）
        :return: 指标计算结果列表
        """
        pass

    @abstractmethod
    def metric_unit(self) -> str:
        """
        获取指标单位。

        :return: 指标单位字符串，如 "%", "MB/s", "GB/s" 等
        """
        pass

    @abstractmethod
    def metric_name(self) -> str:
        """
        获取指标名称。

        :return: 指标名称字符串
        """
        pass

    def supported_simulators(self) -> Optional[List[str]]:
        """
        获取该指标支持的仿真器列表。

        :return: 支持的仿真器名称列表，None 表示支持所有仿真器
        """
        return None
