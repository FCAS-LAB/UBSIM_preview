#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""CsvReporter 模块单元测试"""

import os
import shutil
import tempfile
import unittest

from src.core.analyzer.reports.csv_reporter import CsvReporter
from src.core.analyzer.metrics.base_metric import MetricResult


class TestCsvReporter(unittest.TestCase):
    """测试 CsvReporter 模块"""

    def setUp(self):
        """创建临时目录"""
        self.temp_dir = tempfile.mkdtemp()

    def tearDown(self):
        """清理临时文件"""
        if os.path.exists(self.temp_dir):
            shutil.rmtree(self.temp_dir)

    def test_export_to_csv(self):
        """测试CSV导出"""
        output_file = os.path.join(self.temp_dir, "test_report")
        reporter = CsvReporter(output_file)
        results = [
            MetricResult(name="Bandwidth", value=85.5, unit="%",
                        start_time="0ps", end_time="1000ps", sim_id="sim1")
        ]
        reporter.export(results)
        csv_file = f"{output_file}.csv"
        self.assertTrue(os.path.exists(csv_file))
        with open(csv_file, 'r') as f:
            content = f.read()
            self.assertIn("Sim ID", content)
            self.assertIn("sim1", content)
        # 测试结束后删除生成的CSV文件
        if os.path.exists(csv_file):
            os.remove(csv_file)


if __name__ == '__main__':
    unittest.main()