#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""ReportsEngine 模块单元测试"""

import unittest

from src.core.analyzer.reports_engine import ReportsEngine
from src.core.analyzer.metrics.base_metric import MetricResult


class TestReportsEngine(unittest.TestCase):
    """测试 ReportsEngine 模块"""

    def test_export_all(self):
        """测试导出到所有报告器"""
        engine = ReportsEngine(report_file="dummy_path")
        results = [
            MetricResult(name="Test", value=10.0, unit="%",
                        start_time="0", end_time="100", sim_id="s1")
        ]
        export_results = engine.export_all(results)
        self.assertIsInstance(export_results, dict)

    def test_export_specific_reporter(self):
        """测试导出到指定报告器"""
        engine = ReportsEngine(report_file="dummy_path")
        results = [MetricResult(name="Test", value=10.0, unit="%",
                               start_time="0", end_time="100", sim_id="s1")]
        engine.export(results, reporter_type="ConsoleReporter")

    def test_export_empty_results(self):
        """测试空结果处理"""
        engine = ReportsEngine(report_file="dummy_path")
        engine.export([])


if __name__ == '__main__':
    unittest.main()