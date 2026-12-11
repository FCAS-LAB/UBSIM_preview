#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
ConsoleReporter 模块 - 控制台报告器
"""

import threading
from typing import List

from src.core.analyzer.metrics.base_metric import MetricResult
from src.core.analyzer.reports.base_reporter import BaseReporter
from src.core.utils.logger import get_logger

logger = get_logger("console_reporter")


class ConsoleReporter(BaseReporter):
    """
    控制台报告器，将指标结果输出到标准输出。
    """

    def __init__(self, report_file: str):
        """
        初始化控制台报告器。

        :param report_file: 报告输出文件
        """
        super().__init__(report_file)

    def export(self, results: List[MetricResult]):
        """
        将指标结果导出到控制台。

        :param results: 指标结果列表
        :return: 格式化后的输出字符串
        """
        if not results:
            return

        # 数据行（不再打印表头，表头由 analyzer.py 统一打印）
        output_lines = []
        for result in results:
            output_lines.append(
                f"{result.sim_id:<12} {result.name:<39} {result.value:>12.4f} {result.unit:>7} "
                f"{result.start_time:>12} {result.end_time:>12}"
            )

        output = "\n".join(output_lines)
        logger.info(output)