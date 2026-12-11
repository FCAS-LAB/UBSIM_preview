#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
MetricsEngine 模块 - 指标计算引擎

该模块提供指标计算功能：
1. 自动发现并加载所有注册的指标实现
2. 根据日志数据计算各种性能指标
3. 支持插件化的指标扩展机制
4. 支持组件化 Parser 架构

指标注册通过继承 BaseMetric 基类实现，系统会自动发现并加载所有子类。
"""

import traceback
from decimal import Decimal
from typing import Dict, List, Optional

from src.core.analyzer.metrics.base_metric import BaseMetric, MetricResult
from src.core.analyzer.parsers.base_parser import BaseParser
from src.core.analyzer.parsers.registry import ParserRegistry
from src.core.utils.utils import load_all_subclasses
from src.core.utils.logger import get_logger

logger = get_logger("metrics_engine")


class MetricsEngine:
    """
    指标计算引擎，负责管理和执行各类性能指标的计算。

    支持多种数据源：
    - 原始日志数据 (log_data)
    - 组件 Parser 解析的数据 (parser_data)
    """

    def __init__(self, sim_id: str, component: str = None):
        """
        初始化指标引擎。

        :param sim_id: 仿真器标识
        :param component: 组件名称（如 'ns3ub', 'gem5', 'ramulator'）
        """
        self.sim_id = sim_id
        self.component = component
        self.metrics = self._find_metrics()
        self._parser = None

        # 注意：Parser 由 Analyzer 创建并通过 set_parser() 设置
        # 不再在 MetricsEngine 内部初始化 Parser

    def set_parser(self, parser: BaseParser):
        """
        设置组件解析器。

        :param parser: Parser 实例
        """
        self._parser = parser
        if parser:
            logger.debug(f"Parser set: {parser.component_name}")

    def calculate_metrics(
        self,
        data: dict,
        start_ts: Decimal,
        end_ts: Decimal,
    ) -> List[MetricResult]:
        """
        计算指定时间范围内的所有指标。

        :param data: 合并的日志数据字典（包含 entries 和其他组件特有数据）
        :param start_ts: 起始时间戳（皮秒）
        :param end_ts: 结束时间戳（皮秒）
        :return: 指标结果列表，每个元素包含指标名称、值、单位和时间范围
        """
        results = []

        # 遍历所有指标
        for metric in self.metrics:
            # 检查是否为组件特定的指标
            if self._is_component_metric(metric):
                # 组件特定指标需要检查是否支持当前组件
                if not self._supports_component(metric):
                    continue

            try:
                metric_results = metric.metric_value(data, start_ts, end_ts)
                for result in metric_results:
                    result.sim_id = self.sim_id
                results.extend(metric_results)
            except Exception as e:
                metric_name = metric.metric_name()
                logger.warning(f"Failed to calculate metric {metric_name}: {e}")
                traceback.print_exc()

        return results

    def _is_component_metric(self, metric: BaseMetric) -> bool:
        """
        判断指标是否为组件特定的指标。

        :param metric: 指标实例
        :return: 如果是组件指标返回 True
        """
        supported = metric.supported_simulators()
        return supported is not None and len(supported) > 0

    def _supports_component(self, metric: BaseMetric) -> bool:
        """
        判断指标是否支持当前组件。

        :param metric: 指标实例
        :return: 如果支持返回 True
        """
        if not self.component:
            return True

        supported = metric.supported_simulators()
        if supported is None:
            return True

        return self.component.lower() in [s.lower() for s in supported]

    def _should_include_metric(self, metric_instance: BaseMetric) -> bool:
        """
        判断指标是否应包含在当前仿真器中。

        :param metric_instance: 指标实例
        :return: 如果应包含返回 True，否则返回 False
        """
        # 如果没有指定组件，包含所有指标
        if not self.component:
            return True

        # 检查是否为组件特定的指标
        supported = metric_instance.supported_simulators()
        if supported is None:
            # 通用指标，支持所有组件
            return True

        # 检查是否支持当前组件
        return self.component.lower() in [s.lower() for s in supported]

    def _find_metrics(self) -> List[BaseMetric]:
        """
        动态发现并加载所有继承自 BaseMetric 的指标类。

        :return: 指标实例列表
        """
        metrics = []
        for metric_class in load_all_subclasses(BaseMetric):
            metric_instance = metric_class()
            if self._should_include_metric(metric_instance):
                metrics.append(metric_instance)
                logger.info(f"Loaded metric: {metric_instance.metric_name()}")
        return metrics

    def get_parser(self) -> Optional[BaseParser]:
        """
        获取当前组件解析器。

        :return: Parser 实例
        """
        return self._parser