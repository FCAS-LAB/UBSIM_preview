#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
BaseParser 模块 - Parser 抽象基类

定义组件解析器的统一接口，所有组件 Parser 都应继承此类。

Parser 能力说明：
1. 解析 stats 日志：从 stats_file 解析流式日志，提取时间戳和键值对
2. 解析实时指标：从 realtime_dir 读取仿真过程中输出的性能指标
3. 解析最终指标：从 final_dir 读取仿真结束后输出的性能指标

实时指标/最终指标 路径从 stats_file 日志中自动提取，Parser 初始化时只需传入 stats_file。
"""

import os
import re
from abc import ABC, abstractmethod
from decimal import Decimal
from typing import Dict, Iterator, List, Optional

import mmap

from src.core.analyzer.parsers.stats_log_parser import ReadProgressStatus, StatsLogParser
from src.core.utils.logger import get_logger

logger = get_logger("base_parser")


class BaseParser(ABC):
    """
    组件解析器抽象基类。

    所有组件 Parser 实现三种能力：
    1. parse_realtime(): 解析实时指标（整合 stats 日志和组件特有日志）
    2. parse_final(): 解析最终指标文件（仿真结束后读取）

    子类必须实现：
    - component_name: 返回组件名称
    - extract_realtime_path(): 从日志行提取实时指标路径
    - extract_final_path(): 从日志行提取最终指标路径
    - _parse_realtime_impl(): 解析组件特有的实时数据
    - parse_final(): 解析最终指标
    """

    def __init__(self, stats_file: str, sim_id: str = None):
        """
        初始化 Parser，从 stats_file 自动提取实时指标/最终指标路径。

        :param stats_file: 主日志文件路径（如 gem5.stats.log）
        :param sim_id: 组件实例名称（如 gem5-0）
        """
        self._stats_file = stats_file
        self._sim_id = sim_id or self.component_name
        self._realtime_dir: Optional[str] = None
        self._final_dir: Optional[str] = None

        # 从 stats_file 中提取实时指标/最终指标路径
        self._extract_paths_from_stats()

        # 初始化 stats 日志解析器
        self._stats_parser = StatsLogParser(
            file_path=self._stats_file,
            simulator=self.component_name
        ) if self._stats_file and os.path.exists(self._stats_file) else None

        # 缓存 stats 解析状态，避免重复读取已完成的文件
        self._stats_finished = False

    def _extract_paths_from_stats(self):
        """
        从 stats_file 日志中扫描提取实时指标路径和最终指标路径。

        :return: None
        """
        if not self._stats_file or not os.path.exists(self._stats_file):
            logger.debug(f"Stats file not found: {self._stats_file}")
            return

        with open(self._stats_file, "r", encoding="utf-8") as f:
            for line in f:
                self._process_stats_line(line)
                if self._realtime_dir and self._final_dir:
                    return

    def _process_stats_line(self, line: str):
        """
        处理单行日志，提取路径信息。

        :param line: 日志行
        """
        line = line.strip()
        if not line:
            return

        # 提取实时指标路径
        if self._realtime_dir is None:
            realtime_path = self.extract_realtime_path(line)
            if realtime_path:
                self._realtime_dir = realtime_path
                logger.info(f"[{self.component_name}] extracted realtime_dir: {self._realtime_dir}")

        # 提取最终指标路径
        if self._final_dir is None:
            final_path = self.extract_final_path(line)
            if final_path:
                self._final_dir = final_path
                logger.info(f"[{self.component_name}] extracted final_dir: {self._final_dir}")

    @property
    @abstractmethod
    def component_name(self) -> str:
        """
        获取组件名称。

        子类必须实现此属性。

        :return: 组件名称字符串，如 'ns3ub', 'gem5', 'ramulator' 等
        """
        pass

    @property
    def realtime_dir(self) -> Optional[str]:
        """
        获取实时指标目录路径。

        :return: 实时指标目录路径
        """
        return self._realtime_dir

    @property
    def final_dir(self) -> Optional[str]:
        """
        获取最终指标目录路径。

        :return: 最终指标目录路径
        """
        return self._final_dir

    @abstractmethod
    def extract_realtime_path(self, log_line: str) -> Optional[str]:
        """
        从日志行提取实时指标目录路径。

        子类需要实现具体的正则匹配模式。

        :param log_line: 日志行内容
        :return: 实时指标目录路径，如果未匹配返回 None
        """
        pass

    @abstractmethod
    def extract_final_path(self, log_line: str) -> Optional[str]:
        """
        从日志行提取最终指标目录路径。

        子类需要实现具体的正则匹配模式。

        :param log_line: 日志行内容
        :return: 最终指标目录路径，如果未匹配返回 None
        """
        pass

    @abstractmethod
    def parse_final(self) -> List[Dict]:
        """
        解析最终指标。

        仿真结束后，从 final_dir 读取并解析组件特有的性能指标。

        子类必须实现此方法。

        :return: 解析后的指标列表，每项包含: sim_id, metric_name, value, note
        """
        pass

    def parse_stats_log(self, start_ts: Decimal, end_ts: Decimal) -> tuple:
        """
        解析 stats 日志，提取时间戳范围内的键值对。

        基于 mmap 流式读取，支持增量读取正在写入的日志文件。

        :param start_ts: 起始时间戳（皮秒）
        :param end_ts: 结束时间戳（皮秒）
        :return: (status_flag, entries_iterator) 元组
                 - status_flag: ReadProgressStatus 状态
                 - entries_iterator: 键值对迭代器
        """
        if not self._stats_parser:
            return (ReadProgressStatus.FINISHED, iter([]))

        try:
            status_flag, content = self._stats_parser.extract_range(start_ts, end_ts)
            entries = self._stats_parser.parse_lines(content)
            return (status_flag, iter(entries))
        except Exception as e:
            logger.warning(f"Failed to parse stats log: {e}")
            return (ReadProgressStatus.FINISHED, iter([]))

    def get_stats_parser(self) -> Optional[StatsLogParser]:
        """
        获取 stats 日志解析器实例。

        :return: StatsLogParser 实例
        """
        return self._stats_parser

    def is_stats_finished(self) -> bool:
        """
        检查 stats 日志是否已解析完成。

        :return: 如果已解析完成返回 True
        """
        return self._stats_finished

    def parse_realtime(self, start_ts: Decimal, end_ts: Decimal) -> tuple:
        """
        按时间范围解析实时指标（流式解析）。

        整合了 stats 日志解析和组件实时日志解析，作为实时日志解析的唯一入口。

        :param start_ts: 起始时间戳（皮秒）
        :param end_ts: 结束时间戳（皮秒）
        :return: (status_flag, data_dict) 元组
                 - status_flag: ReadProgressStatus 综合状态
                 - data_dict: 包含 'entries'（stats日志数据）和组件特有数据
        """
        # 解析 stats 日志，提取时间戳范围内的键值对
        entries = []
        stats_status = ReadProgressStatus.NORMAL

        if self._stats_parser and not self._stats_finished:
            try:
                stats_status, content = self._stats_parser.extract_range(start_ts, end_ts)
                entries = self._stats_parser.parse_lines(content)
                entries = list(entries)  # 将迭代器转为列表
            except Exception as e:
                logger.warning(f"Failed to parse stats log: {e}")
                stats_status = ReadProgressStatus.FINISHED
        else:
            stats_status = ReadProgressStatus.FINISHED

        # 如果 stats 解析完成，缓存状态，后续不再调用 _stats_parser
        if stats_status == ReadProgressStatus.FINISHED:
            self._stats_finished = True

        # 构建返回数据，包含 stats_data
        data = {"stats_data": entries}

        # 调用子类实现的钩子方法，添加组件特有数据，获取组件解析状态
        impl_status = self._parse_realtime_impl(start_ts, end_ts, data)

        # 定义状态的优先级权重（数字越大，优先级越高）
        STATUS_PRIORITY = {
            ReadProgressStatus.FINISHED: 1,  # 优先级最低：遇谁都妥协（返回另一方）
            ReadProgressStatus.PENDING: 2,   # 优先级中下：只覆盖 FINISHED
            ReadProgressStatus.NO_DATA: 3,   # 优先级中上：只遇到 NORMAL 才妥协
            ReadProgressStatus.NORMAL: 4     # 优先级最高：只要有它（且不全同）就必然是它
        }

        # 对比 stats_status 和 impl_status 的权重，返回权重较大的状态
        overall_status = max(stats_status, impl_status, key=lambda s: STATUS_PRIORITY[s])

        # 特殊规则，当仿真结束后调用，则stats_status默认为FINISHED，此时需要一直读取realtime数据直到PENDING
        if stats_status == ReadProgressStatus.FINISHED:
            if impl_status == ReadProgressStatus.PENDING:
                # 当stats_status为FINISHED时，不等待parse解析结束
                overall_status = ReadProgressStatus.FINISHED
        
        return (overall_status, data)

    def _parse_realtime_impl(self, start_ts: Decimal, end_ts: Decimal, data: dict) -> ReadProgressStatus:
        """
        子类实现钩子：向 data 中添加组件特有的实时数据。

        子类可覆盖此方法，向 data 字典中添加组件特有数据（如 port_trace、packet_trace）。

        :param start_ts: 起始时间戳
        :param end_ts: 结束时间戳
        :param data: 数据字典，会被修改
        :return: ReadProgressStatus 状态
        """
        return ReadProgressStatus.FINISHED

    def get_supported_metrics(self) -> List[str]:
        """
        获取该 Parser 支持的指标名称列表。

        子类可覆盖此方法，返回支持的指标名称。
        默认返回空列表。

        :return: 指标名称列表
        """
        return []