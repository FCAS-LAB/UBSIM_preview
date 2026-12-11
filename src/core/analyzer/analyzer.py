#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
Analyzer 模块 - UBSIM统计分析的协调器

该模块提供Analyzer类，协调LogParser、MetricsEngine、ReportsEngine完成：
1. 解析仿真日志文件，提取性能统计数据
2. 根据配置的指标类型计算相应性能指标
3. 生成多种格式报告（控制台、CSV等）
4. 支持组件化 Parser 架构
"""

import threading
import time
from decimal import Decimal
from typing import Dict, Optional
from itertools import chain

from src.core.analyzer.metrics_engine import MetricsEngine
from src.core.analyzer.reports_engine import ReportsEngine
from src.core.analyzer.parsers.registry import ParserRegistry
from src.core.analyzer.parsers.stats_log_parser import ReadProgressStatus
from src.core.utils.constant import constant
from src.core.utils.logger import get_logger
from src.core.utils.utils import convert_time

logger = get_logger("analyzer")

# 全局变量：跟踪是否已打印过固定数据表头（按仿真器类型）
FIXED_DATA_HEADER_PRINTED: set = set()

# 全局锁：保护表头打印的线程安全
_FIXED_HEADER_LOCK = threading.Lock()


class Analyzer:
    """
    一个 Analyzer 负责对接一个仿真器，导出若干份不同形式文件的报告。

    支持组件化 Parser：
    - 通过 -s 参数指定仿真器（ns3ub、gem5、ramulator）
    - 自动根据仿真器类型选择对应的 Parser
    - 仿真结束后自动调用 parse_final() 解析最终指标
    """

    def __init__(
        self,
        log_file: str,
        output_file_path: str,
        log_file_prefix: str,
        rate: str,
        simulator: str = None
    ):
        """
        Analyzer 初始化。

        :param log_file: 输入日志路径（.stats.log）
        :param output_file_path: 输出文件路径
        :param log_file_prefix: 报告文件名
        :param rate: 统计时间窗口大小
        :param simulator: 仿真器名称（如 'ns3ub', 'gem5', 'ramulator'）
        """
        self.log_file = log_file
        self.output_file_path = output_file_path
        self.log_file_prefix = log_file_prefix
        self.time_window = convert_time(rate, constant.SIMULATOR_TIME_UNIT)
        self.simulator = simulator

        # 校验 simulator 参数
        if not simulator:
            raise ValueError("simulator parameter is required. Supported values: ns3ub, gem5, ramulator")

        # 组件 Parser 实例
        self._parser = None

        # 自适应输出控制：上次输出的最大时间戳
        self._last_output_max_ts = Decimal(0)

    def _init_parser(self):
        """
        初始化组件解析器，根据 simulator 自动选择。

        Parser 从 log_file (stats_file) 自动提取实时指标/最终指标路径。
        """
        if not self.simulator:
            return

        self._parser = ParserRegistry.create(
            component_name=self.simulator,
            stats_file=self.log_file,
            sim_id=self.log_file_prefix
        )
        if self._parser:
            logger.debug(f"Initialized parser for simulator: {self.simulator}")

    def run(self):
        """
        执行完整的分析流程：解析日志 -> 计算指标 -> 生成报告。

        :return: None
        """
        # 初始化组件 Parser
        self._init_parser()

        # 创建指标引擎
        engine = MetricsEngine(
            sim_id=self.log_file_prefix,
            component=self.simulator
        )

        # 设置 Parser
        if self._parser:
            engine.set_parser(self._parser)

        # 创建报告引擎
        exporter = ReportsEngine(report_file=self.output_file_path)

        # 数据缓存：用于累积未输出的数据
        cached_data = {}

        # 流式解析主循环
        all_finished = False
        retry_times = constant.ANALYZER_RETRY_TIMES

        while self._parser and not all_finished:
            status_flag, data = self._read_realtime_batch(self._last_output_max_ts)

            # PENDING 状态处理
            if status_flag == ReadProgressStatus.PENDING:
                if self._handle_pending_status(retry_times):
                    retry_times -= 1
                    continue
                break

            retry_times = constant.ANALYZER_RETRY_TIMES
            all_finished = status_flag == ReadProgressStatus.FINISHED

            # 如果 Parser 返回 NO_DATA 状态，推进时间并继续读取
            if status_flag == ReadProgressStatus.NO_DATA:
                self._output_metrics(cached_data, engine, exporter)
                cached_data = {}
                continue

            # 将读取到的数据合并到缓存中
            for key, value in data.items():
                if key not in cached_data:
                    cached_data[key] = []
                if isinstance(value, list):
                    cached_data[key].extend(value)
                else:
                    cached_data[key].append(value)

            # 检查是否到达输出时机：缓存数据的时间跨度达到 time_window
            current_max_ts = self._get_max_timestamp(cached_data)
            ts_since_last_output = current_max_ts - self._last_output_max_ts

            if ts_since_last_output >= self.time_window:
                self._output_metrics(cached_data, engine, exporter)
                cached_data = {}

        # 最后一次输出（如果有未输出的缓存数据）
        if cached_data:
            self._output_metrics(cached_data, engine, exporter)

        # 仿真结束后，解析最终指标
        self._process_final_data(engine, exporter)

    def _handle_pending_status(self, retry_times: int) -> bool:
        """
        处理 PENDING 状态，等待后决定是否继续重试。

        :param retry_times: 剩余重试次数
        :return: True 表示继续等待（is_waiting），False 表示重试次数耗尽
        """
        if retry_times <= 0:
            logger.error("Checked multiple times, but there's no end symbol in the file.")
            return False

        with constant.console.status(
            f"[Waiting] The log file might still be expanding, retry remaining: {retry_times} "
        ):
            time.sleep(constant.ANALYZER_RETRY_INTERVAL)
        return True

    def _read_realtime_batch(self, start_ts: Decimal) -> tuple:
        """
        分批读取所有实时日志数据（整合了 stats 日志和组件特有日志）。

        通过 parse_realtime 统一获取所有数据，简化调用逻辑。

        :param start_ts: 起始时间戳
        :return: (status_flag, data) 元组
                 - status_flag: ReadProgressStatus 状态
                 - data: 合并的日志数据字典
        """
        if not self._parser:
            return (ReadProgressStatus.FINISHED, {})

        end_ts = start_ts + self.time_window
        return self._parser.parse_realtime(start_ts, end_ts)

    def _get_max_timestamp(self, data: dict) -> Decimal:
        """
        从合并的数据字典中提取最大时间戳。

        适配不同的数据格式，提取时间戳时不绑定特定 Parser 逻辑。
        data 格式：{'stats_data': [...], 'port_trace': [...], 'packet_trace': [...], ...}

        :param data: 合并的日志数据字典
        :return: 最大时间戳（皮秒），若未找到则返回 Decimal(0)
        """
        # 过滤非列表成员
        valid_lists = (v for v in data.values() if isinstance(v, list))
        # 惰性扁平化：利用 itertools.chain 将多个子列表在逻辑上“缝合”为单一流式迭代器
        items_gen = chain.from_iterable(valid_lists)
        
        # 提取时间戳
        ts_gen = (self._extract_timestamp(item) for item in items_gen)
        
        # 聚合求最大值
        trace_max = max(ts_gen, default=Decimal(-1))
        
        return max(self._last_output_max_ts, trace_max)

    def _extract_timestamp(self, item) -> Decimal:
        """
        从单个数据项中提取时间戳。

        支持从字典格式（如 {'timestamp': ts, ...}）或元组格式（如 (ts, ...)）中提取时间戳。
        若提取失败则返回 Decimal(-1)。

        :param item: 单个数据项（字典或元组/列表）
        :return: 时间戳值，若提取失败则返回 Decimal(-1)
        """
        val = None
        
        if isinstance(item, dict):
            # 获取第一个存在的 key 的值。这种写法避免了深层嵌套的 if/for。
            val = next((item[k] for k in ('timestamp', 'ts', 'time') if k in item), None)
        elif isinstance(item, (list, tuple)) and item:
            val = item[0]

        if val is not None:
            return Decimal(str(val))
                
        return Decimal(-1)

    def _process_final_data(self, engine: MetricsEngine, exporter: ReportsEngine):
        """
        处理最终指标数据（仿真结束后）。

        调用 Parser 的 parse_final() 方法解析最终指标。

        :param engine: 指标引擎
        :param exporter: 报告引擎
        """
        simulator_key = self.simulator or "unknown"

        # 使用线程锁确保检查和添加操作的原子性
        with _FIXED_HEADER_LOCK:
            if simulator_key not in FIXED_DATA_HEADER_PRINTED:
                # 第一次处理该类型仿真器，打印表头
                logger.info("=" * 100)
                logger.info(f"{'Final Data Report - ' + simulator_key.upper(): ^100}")
                logger.info("=" * 100)
                logger.info(f"{'Sim ID':<12} {'Metric Name':<39} {'Value':>12}")
                logger.info("-" * 100)
                # 标记已打印
                FIXED_DATA_HEADER_PRINTED.add(simulator_key)

        # 调用 Parser 的 parse_final() 解析最终指标
        if self._parser:
            try:
                final_data = self._parser.parse_final()
                if final_data:
                    logger.info(f"Parsed {len(final_data)} final metrics from parser")
            except Exception as e:
                logger.warning(f"Failed to parse final data: {e}")

    def _output_metrics(self, data: dict, engine: MetricsEngine, exporter: ReportsEngine):
        """
        计算并导出指标，然后更新状态。

        :param data: 缓存的数据字典
        :param engine: 指标引擎
        :param exporter: 报告引擎
        """
        # 计算指标
        results = engine.calculate_metrics(data, self._last_output_max_ts, self._last_output_max_ts + self.time_window)
        # 导出报告
        exporter.export(results)

        # 更新上次输出的最大时间戳
        self._last_output_max_ts = self._last_output_max_ts + self.time_window


def create_analyzer(
    log_file: str,
    output_file_path: str,
    log_file_prefix: str,
    rate: str,
    simulator: str = None
) -> Analyzer:
    """
    创建 Analyzer 实例的工厂函数。

    :param log_file: 输入日志路径
    :param output_file_path: 输出文件路径
    :param log_file_prefix: 报告文件名
    :param rate: 统计时间窗口大小
    :param simulator: 仿真器名称
    :return: Analyzer 实例
    """
    return Analyzer(
        log_file=log_file,
        output_file_path=output_file_path,
        log_file_prefix=log_file_prefix,
        rate=rate,
        simulator=simulator
    )