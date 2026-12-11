#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
MemoryMetrics 模块 - 内存带宽指标

该模块实现内存带宽统计：
1. MemoryBandwidthMetric: 内存带宽（ramulator）

数据示例：
    [
        {'type': 'TX', 'op': 'read', 'reqId': '1', 'ts': '1000', 'len': '64'},
        {'type': 'RX', 'op': 'read_resp', 'reqId': '1', 'ts': '1500', 'len': '64'},
        ...
    ]
"""

from decimal import Decimal
from typing import List, Optional

from src.core.analyzer.metrics.base_metric import BaseMetric, MetricResult
from src.core.utils.constant import constant


class MemoryBandwidthMetric(BaseMetric):
    """
    内存带宽统计指标实现。

    计算公式：带宽 = 总传输字节数 / 时间间隔 (bytes/s)
    支持 ramulator 内存带宽统计
    """

    def supported_simulators(self) -> Optional[List[str]]:
        """获取该指标支持的仿真器列表。"""
        return ["ramulator"]

    def metric_unit(self) -> str:
        """获取指标单位。"""
        return "MB/s"

    def metric_name(self) -> str:
        """获取指标名称。"""
        return "Memory Bandwidth"

    def _is_valid_entry(self, entry: dict) -> bool:
        """
        判断条目是否为有效的 TX 或 RX 传输条目。

        检查条目类型、len 和 ts 字段是否存在且为可计算的类型。
        len 和 ts 可以是 int、float 或字符串类型（从日志解析出来通常是字符串）。

        :param entry: 日志条目字典
        :return: 是否为有效条目
        """
        entry_type = entry.get('type', '')
        if not (entry_type.startswith('TX') or entry_type.startswith('RX')):
            return False
        len_val = entry.get('len')
        ts_val = entry.get('ts')
        # 检查字段存在且类型正确（排除 list、dict 等不可计算的类型）
        return len_val is not None and ts_val is not None and \
               isinstance(len_val, (int, float, str)) and \
               isinstance(ts_val, (int, float, str))

    def _calculate_bandwidth(self, data: list[dict], start_ts: Decimal, end_ts: Decimal) -> float:
        """计算带宽值。"""
        # 从 data 中提取 stats_data
        if isinstance(data, dict):
            entries = data.get("stats_data", [])
        else:
            entries = data

        valid_entries = [e for e in entries if self._is_valid_entry(e)]

        duration_ps = float(end_ts - start_ts)
        if duration_ps <= 0:
            return 0.0

        duration_s = duration_ps / 1e12
        total_bytes = sum(int(e['len']) for e in valid_entries)
        bandwidth_bps = total_bytes / duration_s
        bandwidth_mbps = bandwidth_bps / 1e6

        return round(bandwidth_mbps, 4)

    def metric_value(self, data: dict, start_ts: Decimal, end_ts: Decimal) -> List[MetricResult]:
        """计算带宽值。"""
        if not data:
            return []

        bandwidth = self._calculate_bandwidth(data, start_ts, end_ts)

        start_time_str = f"{start_ts}{constant.SIMULATOR_TIME_UNIT}"
        end_time_str = f"{end_ts}{constant.SIMULATOR_TIME_UNIT}"

        return [MetricResult(
            name=self.metric_name(),
            value=bandwidth,
            unit=self.metric_unit(),
            start_time=start_time_str,
            end_time=end_time_str,
            sim_id=""
        )]