#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""ConsoleReporter 模块单元测试"""

import unittest
from unittest.mock import patch

from src.core.analyzer.reports.console_reporter import ConsoleReporter
from src.core.analyzer.metrics.base_metric import MetricResult


class TestConsoleReporter(unittest.TestCase):
    """测试 ConsoleReporter 模块"""

    @patch('src.core.analyzer.reports.console_reporter.logger')
    def test_export_with_results(self, mock_logger):
        """测试控制台输出"""
        reporter = ConsoleReporter("dummy_path")
        results = [
            MetricResult(name="Test Metric", value=85.5, unit="%",
                        start_time="0ps", end_time="1000ps", sim_id="sim1")
        ]
        reporter.export(results)
        mock_logger.info.assert_called_once()

    def test_export_empty_results(self):
        """测试空结果不输出"""
        reporter = ConsoleReporter("dummy_path")
        reporter.export([])


if __name__ == '__main__':
    unittest.main()
