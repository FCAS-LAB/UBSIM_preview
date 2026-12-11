#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
CsvReporter 模块 - CSV文件报告器

该模块实现CSV文件输出报告功能：
1. 将指标结果保存为CSV格式文件
2. 支持追加写入，多次分析结果追加到同一文件
3. 自动处理表头，仅在文件首次创建时写入表头

输出文件格式示例：
    Sim ID,Metric Name,Value,Unit,Start Time,End Time
    sim_0,Memory Bandwidth Utilization,85.2345,%,0,1000000
    sim_0,Memory Bandwidth Utilization,90.1234,%,1000000,2000000
"""
import csv
import os
from typing import List

from src.core.analyzer.metrics.base_metric import MetricResult
from src.core.analyzer.reports.base_reporter import BaseReporter


class CsvReporter(BaseReporter):
    """
    CSV报告器，将指标结果输出到CSV文件。
    """

    def __init__(self, report_file: str):
        """
        初始化CSV报告器。

        :param report_file: 报告文件
        """
        super().__init__(report_file)
        self.output_file_path = f"{report_file}.csv"

    def export(self, results: List[MetricResult]):
        """将指标结果导出到CSV文件。"""
        is_empty = not os.path.exists(self.output_file_path) or os.path.getsize(self.output_file_path) == 0
        sorted_results = sorted(results, key=lambda x: x.start_time)

        # 使用 os.open 设置 0o600 权限 (仅所有者读写)
        fd = os.open(self.output_file_path, os.O_WRONLY | os.O_CREAT | os.O_APPEND, 0o600)
        with os.fdopen(fd, 'a', encoding='utf-8', newline='') as f:
            writer = csv.writer(f)
            if is_empty:
                writer.writerow(["Sim ID", "Metric Name", "Value", "Unit", "Start Time", "End Time"])

            for r in sorted_results:
                writer.writerow([r.sim_id, r.name, r.value, r.unit, r.start_time, r.end_time])
