#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
NetworkMetrics 模块 - 网络带宽指标

该模块实现网络侧带宽统计：
1. Ns3ubPortBandwidthMetric: ns3ub 端口带宽吞吐
2. Ns3ubTaskLatencyMetric: ns3ub 任务耗时
"""

from collections import defaultdict
from decimal import Decimal
from typing import Dict, List

from src.core.analyzer.metrics.base_metric import BaseMetric, MetricResult
from src.core.utils.constant import constant


# ============================================================================
# ns3ub 网络指标
# ============================================================================

class Ns3ubPortBandwidthMetric(BaseMetric):
    """
    ns3ub 端口带宽指标。

    基于 PortTrace 数据计算每个端口的发送/接收带宽。
    """

    def metric_name(self) -> str:
        """获取指标名称。"""
        return "ns3ub_port_bandwidth"

    def metric_unit(self) -> str:
        """获取指标单位。"""
        return "GB/s"

    def metric_value(self, data: dict, start_ts: Decimal, end_ts: Decimal) -> List[MetricResult]:
        """
        计算端口带宽。

        :param data: 包含 port_trace 的数据字典
        :param start_ts: 起始时间戳
        :param end_ts: 结束时间戳
        :return: 端口带宽指标列表
        """
        port_trace = data.get("port_trace", [])
        if not port_trace:
            return []

        start_s = float(start_ts) / 1_000_000_000_000
        end_s = float(end_ts) / 1_000_000_000_000
        duration_s = end_s - start_s
        
        start_time_str = f"{start_ts}{constant.SIMULATOR_TIME_UNIT}"
        end_time_str = f"{end_ts}{constant.SIMULATOR_TIME_UNIT}"

        if duration_s <= 0:
            return []

        port_stats = defaultdict(lambda: {"tx_bytes": 0, "rx_bytes": 0})
        for ts_us, direction, port_id, size in port_trace:
            if direction == "Tx":
                port_stats[port_id]["tx_bytes"] += size
            else:
                port_stats[port_id]["rx_bytes"] += size

        results = []
        for port_id, stats in sorted(port_stats.items()):
            tx_bw = (stats["tx_bytes"] / duration_s) / (1024 ** 3)
            results.append(MetricResult(
                name=f"ns3ub_port_{port_id}_tx_bandwidth",
                value=round(tx_bw, 6),
                unit="GB/s",
                start_time=start_time_str,
                end_time=end_time_str,
                sim_id="ns3ub"
            ))

            rx_bw = (stats["rx_bytes"] / duration_s) / (1024 ** 3)
            results.append(MetricResult(
                name=f"ns3ub_port_{port_id}_rx_bandwidth",
                value=round(rx_bw, 6),
                unit="GB/s",
                start_time=start_time_str,
                end_time=end_time_str,
                sim_id="ns3ub"
            ))

        return results

    def supported_simulators(self) -> List[str]:
        """返回支持的组件列表。"""
        return ["ns3ub"]


class Ns3ubTaskLatencyMetric(BaseMetric):
    """
    ns3ub 任务耗时指标。

    基于 PacketTrace 数据计算每个任务的耗时。
    任务耗时 = Last Packet ACKs 时间 - First Packet Sends 时间
    """

    def __init__(self):
        """初始化任务耗时指标。"""
        super().__init__()
        self._task_first_send: Dict[int, float] = {}

    def metric_name(self) -> str:
        """获取指标名称。"""
        return "ns3ub_task_latency"

    def metric_unit(self) -> str:
        """获取指标单位。"""
        return "us"

    def metric_value(self, data: dict, start_ts: Decimal, end_ts: Decimal) -> List[MetricResult]:
        """
        计算任务耗时。

        :param data: 包含 packet_trace 的数据字典
        :param start_ts: 起始时间戳
        :param end_ts: 结束时间戳
        :return: 任务延迟指标列表
        """
        packet_trace = data.get("packet_trace", [])
        if not packet_trace:
            return []

        results = []
        
        start_time_str = f"{start_ts}{constant.SIMULATOR_TIME_UNIT}"
        end_time_str = f"{end_ts}{constant.SIMULATOR_TIME_UNIT}"

        for packet in packet_trace:
            task_id = packet.get("task_id", -1)
            # packet_trace 中 timestamp 单位为 ps，需要转换为 us
            ts_ps = packet.get("timestamp", 0)
            ts_us = float(ts_ps) / 1_000_000  # ps -> us
            event = packet.get("event", "")

            if task_id < 0:
                continue

            if "First Packet Sends" in event:
                if task_id not in self._task_first_send:
                    self._task_first_send[task_id] = ts_us

            elif "Last Packet ACKs" in event:
                if task_id in self._task_first_send:
                    first_send = self._task_first_send[task_id]
                    latency_us = ts_us - first_send

                    results.append(MetricResult(
                        name=f"ns3ub_task_{task_id}_latency",
                        value=round(latency_us, 3),
                        unit="us",
                        start_time=start_time_str,
                        end_time=end_time_str,
                        sim_id="ns3ub"
                    ))

                    del self._task_first_send[task_id]

        return results

    def supported_simulators(self) -> List[str]:
        """返回支持的组件列表。"""
        return ["ns3ub"]