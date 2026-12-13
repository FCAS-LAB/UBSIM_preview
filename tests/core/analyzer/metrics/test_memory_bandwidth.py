#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
MemoryBandwidthMetric 模块单元测试
"""

import unittest
from decimal import Decimal

from src.core.analyzer.metrics.memory_metrics import MemoryBandwidthMetric
from src.core.analyzer.metrics.base_metric import MetricResult


class TestMemoryBandwidthMetric(unittest.TestCase):
    """测试 MemoryBandwidthMetric 模块"""

    def setUp(self):
        """创建测试对象"""
        self.metric = MemoryBandwidthMetric()

    def test_supported_simulators(self):
        """测试支持的仿真器列表"""
        result = self.metric.supported_simulators()
        self.assertEqual(result, ['ramulator'])

    def test_metric_unit(self):
        """测试指标单位"""
        result = self.metric.metric_unit()
        self.assertEqual(result, "MB/s")

    def test_metric_name(self):
        """测试指标名称"""
        result = self.metric.metric_name()
        self.assertEqual(result, "Memory Bandwidth")

    def test_is_valid_entry_valid_tx(self):
        """测试有效的 TX 条目"""
        entry = {'type': 'TX', 'op': 'read', 'ts': '1000', 'len': '64'}
        self.assertTrue(self.metric._is_valid_entry(entry))

    def test_is_valid_entry_valid_rx(self):
        """测试有效的 RX 条目"""
        entry = {'type': 'RX', 'op': 'write', 'ts': '2000', 'len': '128'}
        self.assertTrue(self.metric._is_valid_entry(entry))

    def test_is_valid_entry_invalid_type(self):
        """测试无效的类型"""
        entry = {'type': 'OTHER', 'ts': '1000', 'len': '64'}
        self.assertFalse(self.metric._is_valid_entry(entry))

    def test_is_valid_entry_missing_len(self):
        """测试缺少 len 字段"""
        entry = {'type': 'TX', 'ts': '1000'}
        self.assertFalse(self.metric._is_valid_entry(entry))

    def test_is_valid_entry_missing_ts(self):
        """测试缺少 ts 字段"""
        entry = {'type': 'TX', 'len': '64'}
        self.assertFalse(self.metric._is_valid_entry(entry))

    def test_is_valid_entry_none_len(self):
        """测试 len 为 None"""
        entry = {'type': 'TX', 'ts': '1000', 'len': None}
        self.assertFalse(self.metric._is_valid_entry(entry))

    def test_calculate_bandwidth_normal(self):
        """测试正常带宽计算"""
        # 模拟数据：1000皮秒内传输128字节（2次，每次64字节）
        # 带宽 = 128 bytes / 1e-9秒 = 128e9 bytes/s = 128000 MB/s
        data = [
            {'type': 'TX', 'op': 'read', 'ts': '0', 'len': '64'},
            {'type': 'RX', 'op': 'read_resp', 'ts': '1000', 'len': '64'},
        ]
        result = self.metric._calculate_bandwidth(data, Decimal(0), Decimal(1000))
        self.assertEqual(result, 128000.0)

    def test_calculate_bandwidth_empty_data(self):
        """测试空数据返回0"""
        result = self.metric._calculate_bandwidth([], Decimal(0), Decimal(1000))
        self.assertEqual(result, 0.0)

    def test_calculate_bandwidth_invalid_entries(self):
        """测试无效条目返回0"""
        data = [
            {'type': 'OTHER', 'op': 'read', 'ts': '0', 'len': '64'},
        ]
        result = self.metric._calculate_bandwidth(data, Decimal(0), Decimal(1000))
        self.assertEqual(result, 0.0)

    def test_calculate_bandwidth_zero_duration(self):
        """测试时间范围为0返回0"""
        data = [
            {'type': 'TX', 'op': 'read', 'ts': '0', 'len': '64'},
        ]
        result = self.metric._calculate_bandwidth(data, Decimal(0), Decimal(0))
        self.assertEqual(result, 0.0)

    def test_calculate_bandwidth_multiple_entries(self):
        """测试多条目带宽计算"""
        # 4次传输，每次64字节，时间范围1000皮秒
        # 带宽 = 256 bytes / 1e-9秒 = 256e9 bytes/s = 256000 MB/s
        data = [
            {'type': 'TX', 'op': 'read', 'ts': '0', 'len': '64'},
            {'type': 'RX', 'op': 'read_resp', 'ts': '250', 'len': '64'},
            {'type': 'TX', 'op': 'write', 'ts': '500', 'len': '64'},
            {'type': 'RX', 'op': 'write_resp', 'ts': '750', 'len': '64'},
        ]
        result = self.metric._calculate_bandwidth(data, Decimal(0), Decimal(1000))
        self.assertEqual(result, 256000.0)

    def test_metric_value_empty_data(self):
        """测试空数据返回空列表"""
        result = self.metric.metric_value([], Decimal(0), Decimal(1000))
        self.assertEqual(result, [])

    def test_metric_value_normal(self):
        """测试正常指标计算"""
        data = [
            {'type': 'TX', 'op': 'read', 'ts': '0', 'len': '64'},
            {'type': 'RX', 'op': 'read_resp', 'ts': '1000', 'len': '64'},
        ]
        results = self.metric.metric_value(data, Decimal(0), Decimal(1000))
        
        self.assertEqual(len(results), 1)
        self.assertIsInstance(results[0], MetricResult)
        self.assertEqual(results[0].name, "Memory Bandwidth")
        self.assertEqual(results[0].value, 128000.0)
        self.assertEqual(results[0].unit, "MB/s")
        self.assertEqual(results[0].start_time, "0ps")
        self.assertEqual(results[0].end_time, "1000ps")

    def test_metric_value_large_data(self):
        """测试大数据量"""
        # 1000次传输，每次64字节，时间范围1秒 = 10^12皮秒
        data = [
            {'type': 'TX', 'op': 'read', 'ts': str(i * 1000000000), 'len': '64'}
            for i in range(1000)
        ]
        # 带宽 = 64000 bytes / 1s = 64000 bytes/s = 0.064 MB/s
        results = self.metric.metric_value(data, Decimal(0), Decimal(1000000000000))
        
        self.assertEqual(len(results), 1)
        # 带宽 = 1000 * 64 bytes / 1s = 64000 bytes/s = 0.064 MB/s
        self.assertEqual(results[0].value, 0.064)


if __name__ == '__main__':
    unittest.main()