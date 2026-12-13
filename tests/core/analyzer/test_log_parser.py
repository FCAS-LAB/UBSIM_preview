#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""StatsLogParser 模块单元测试"""

import os
import tempfile
import unittest
from decimal import Decimal
from unittest.mock import patch

from src.core.analyzer.parsers.stats_log_parser import StatsLogParser, ReadProgressStatus


class TestStatsLogParser(unittest.TestCase):
    """测试 StatsLogParser 模块"""

    def setUp(self):
        """创建临时日志文件"""
        self.temp_file = tempfile.NamedTemporaryFile(mode='w', delete=False, suffix='.log')
        self.temp_file.write("ts=0 len=8 op=write reqId=1 type=TX-stats: len=8 op=write\n")
        self.temp_file.write("ts=100 len=8 op=read reqId=2 type=RX-stats: len=8 op=read\n")
        self.temp_file.write("Simulation execution completed\n")
        self.temp_file_path = self.temp_file.name
        self.temp_file.close()

    def tearDown(self):
        """清理临时文件"""
        try:
            if os.path.exists(self.temp_file_path):
                os.remove(self.temp_file_path)
        except PermissionError:
            pass

    def test_parse_line(self):
        """测试单行日志解析"""
        parser = StatsLogParser(self.temp_file_path)
        line = "ts=100 len=8 op=read reqId=2 type=RX-stats: len=8 op=read reqId=2"
        result = parser._parse_line(line)
        self.assertEqual(result.get('len'), '8')
        self.assertEqual(result.get('op'), 'read')
        del parser

    def test_parse_lines(self):
        """测试多行日志解析"""
        parser = StatsLogParser(self.temp_file_path)
        content = "ts=0 len=8 op=write reqId=1 type=TX-stats: len=8 op=write\nts=100 len=8 op=read reqId=2 type=RX-stats: len=8 op=read"
        results = parser.parse_lines(content)
        self.assertEqual(len(results), 2)
        self.assertEqual(results[0].get('len'), '8')
        self.assertEqual(results[1].get('op'), 'read')
        del parser

    def test_parse_empty_content(self):
        """测试空内容解析"""
        parser = StatsLogParser(self.temp_file_path)
        results = parser.parse_lines("")
        self.assertEqual(results, [])
        del parser

    def test_extract_range_normal(self):
        """测试正常时间范围提取"""
        parser = StatsLogParser(self.temp_file_path)
        status, content = parser.extract_range(Decimal(0), Decimal(50))
        self.assertEqual(status, ReadProgressStatus.NORMAL)
        self.assertIn('ts=0', content)
        del parser

    def test_extract_range_pending(self):
        """测试文件为空时的PENDING状态"""
        empty_file = tempfile.NamedTemporaryFile(delete=False, suffix='.log')
        empty_file_path = empty_file.name
        empty_file.close()
        try:
            parser = StatsLogParser(empty_file_path)
            with patch.object(parser, '_try_refresh_on_eof', return_value=False):
                status, _ = parser.extract_range(Decimal(0), Decimal(50))
                self.assertEqual(status, ReadProgressStatus.PENDING)
            del parser
        finally:
            try:
                os.remove(empty_file_path)
            except PermissionError:
                pass

    def test_extract_range_finished(self):
        """测试遇到终止信号"""
        parser = StatsLogParser(self.temp_file_path)
        status, content = parser.extract_range(Decimal(0), Decimal(200))
        self.assertEqual(status, ReadProgressStatus.FINISHED)
        del parser


if __name__ == '__main__':
    unittest.main()