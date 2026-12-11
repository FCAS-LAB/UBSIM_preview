#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
BaseReporter 模块 - 报告器基类定义

该模块定义了报告器系统的核心抽象类：
报告器可以输出到控制台、文件（CSV、JSON等）或其他目标。
"""

from abc import ABC, abstractmethod
from typing import List

from src.core.analyzer.metrics.base_metric import MetricResult


class BaseReporter(ABC):
    """
    报告器抽象基类，所有自定义报告器都需要继承此类。

    属性：
        output_path: 报告输出目录路径
        report_name: 报告文件名（不含扩展名）

    子类必须实现以下抽象方法：
    - export(): 导出指标结果到指定格式
    """

    def __init__(self, report_file: str):
        """
        初始化报告器。

        :param report_file: 报告文件
        """
        self.report_file = report_file

    @abstractmethod
    def export(self, results: List[MetricResult]):
        """
        导出指标结果到指定格式。

        :param results: 指标结果列表
        :return: 导出后的字符串
        """
        pass
