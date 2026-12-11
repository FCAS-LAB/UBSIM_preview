#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
ReportsEngine 模块 - 报告生成引擎

该模块提供报告生成功能：
1. 自动发现并加载所有注册的报告器
2. 支持多种输出格式（控制台、CSV等）
3. 插件化的报告器扩展机制

报告器注册通过继承 BaseReporter 基类实现，系统会自动发现并加载所有子类。
"""
from typing import List

from src.core.analyzer.metrics.base_metric import MetricResult
from src.core.analyzer.reports.base_reporter import BaseReporter
from src.core.utils.utils import load_all_subclasses


class ReportsEngine:
    """
    报告生成引擎，负责管理和执行各类报告的输出。
    """

    def __init__(self, report_file: str):
        """
        初始化报告引擎，自动发现并加载所有注册的报告器。

        :param report_file: 报告文件
        """
        self.report_file = report_file
        self.reporters = self._find_reporters()

    def export_all(self, results: List[MetricResult]) -> dict:
        """
        使用所有报告器导出结果。

        :param results: 指标结果列表
        :return: 字典，键为报告器类名，值为导出结果字符串
        """
        export_results = {}
        for reporter in self.reporters:
            report_name = reporter.__class__.__name__
            export_results[report_name] = reporter.export(results)
        return export_results

    def export(self, results: List[MetricResult], reporter_type: str = None):
        """
        导出指标结果到指定格式的报告。

        :param results: 指标结果列表
        :param reporter_type: 报告器类型名称，如果为None则导出到所有报告器
        :return: 导出结果字符串
        """
        if not results:
            return
        if reporter_type is None:
            # 默认导出到所有报告器
            self.export_all(results)

        # 查找指定类型的报告器
        for reporter in self.reporters:
            if reporter.__class__.__name__ == reporter_type:
                reporter.export(results)

    def _find_reporters(self):
        """
        动态发现并加载所有继承自 BaseReporter 的报告器类。

        :return: 报告器实例列表
        """
        reporters = []
        for reporter_class in load_all_subclasses(BaseReporter):
            reporter_instance = reporter_class(report_file=self.report_file)
            reporters.append(reporter_instance)
        return reporters
