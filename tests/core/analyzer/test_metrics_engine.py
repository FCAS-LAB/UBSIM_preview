#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""MetricsEngine 模块单元测试"""

import unittest
from decimal import Decimal

from src.core.analyzer.metrics_engine import MetricsEngine
from src.core.analyzer.metrics.base_metric import MetricResult


class TestMetricsEngine(unittest.TestCase):
    """测试 MetricsEngine 模块"""

    def test_calculate_metrics_with_data(self):
        """测试指标计算"""
        # 使用 ramulator 作为 sim_id，因为 BandwidthMetric 只支持 ramulator
        engine = MetricsEngine(sim_id="ramulator")
        data = [
            {'len': '8', 'type': 'TX', 'op': 'read', 'ts': '0'},
            {'len': '8', 'type': 'RX', 'op': 'read_resp', 'ts': '1000'},
        ]
        results = engine.calculate_metrics(data, Decimal(0), Decimal(1000000))
        self.assertIsInstance(results, list)
        self.assertGreater(len(results), 0)
        for r in results:
            self.assertIsInstance(r, MetricResult)
            self.assertEqual(r.sim_id, "ramulator")

    def test_calculate_metrics_empty_data(self):
        """测试空数据返回空列表"""
        engine = MetricsEngine(sim_id="test_sim")
        results = engine.calculate_metrics([], Decimal(0), Decimal(1000000))
        self.assertEqual(results, [])


if __name__ == '__main__':
    unittest.main()