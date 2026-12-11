#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
Ns3ubParser 模块 - ns3ub 组件解析器

解析 ns3ub 组件产生的多种日志文件：
1. PortTrace (流式实时): runlog/PortTrace_node_*_port_*.tr
   格式: [0.001us] Port Tx/Rx, port ID: 0 PacketSize: 4174
2. PacketTrace (流式实时): runlog/PacketTrace_node_*.tr
   格式: [0.001us] First Packet Sends, taskId: 0 srcTpn: 0 destTpn: 0 ...
3. CSV 最终指标: output/ 目录下的统计文件（仿真结束后读取）

路径说明：
- 实时指标: runlog/ 目录（仿真过程中可读的流式日志）
- 最终指标: output/ 目录（仿真结束后输出的统计文件）
"""

import csv
import glob
import mmap
import os
import re
from decimal import Decimal
from typing import Dict, Iterator, List, Optional, Tuple

from src.core.analyzer.parsers.base_parser import BaseParser
from src.core.analyzer.parsers.stats_log_parser import ReadProgressStatus
from src.core.utils.logger import get_logger

logger = get_logger("ns3ub_parser")


class Ns3ubParser(BaseParser):
    """
    ns3ub 组件解析器。

    支持解析多种 ns3ub 日志格式：
    - PortTrace: 端口追踪日志（runlog/ 目录，实时）
    - PacketTrace: 数据包追踪日志（runlog/ 目录，实时）
    - CSV 汇总: output/ 目录（仿真结束后读取）
    """

    # 组件名称
    COMPONENT_NAME = "ns3ub"

    # PortTrace 行格式: [时间] Port Tx/Rx, port ID: X PacketSize: Y
    PORT_TRACE_PATTERN = re.compile(
        r"\[([\d.]+)us\]\s+Port\s+(Tx|Rx),\s+port ID:\s+(\d+)\s+PacketSize:\s+(\d+)"
    )

    # PacketTrace 行格式: [时间] Event, key=value ...
    PACKET_TRACE_PATTERN = re.compile(
        r"\[([\d.]+)us\]\s+(\w+(?:\s+\w+)*),\s?(.*)"
    )

    # runlog 目录下的日志文件模式（实时指标）
    PORT_TRACE_PATTERN_GLOB = "PortTrace_node_*_port_*.tr"
    PACKET_TRACE_PATTERN_GLOB = "PacketTrace_node_*.tr"

    # output 目录下的最终指标文件名
    FINAL_STATS_FILE = "final_stats.csv"

    # 正则模式：从日志行提取 Run case 路径
    RUN_CASE_PATTERN = re.compile(r"Run\s+case:\s*(\S+)")

    def __init__(self, stats_file: str = None, sim_id: str = None):
        """
        初始化 ns3ub 解析器。

        父类 BaseParser 会自动从 stats_file 中提取 _realtime_dir 和 _final_dir。

        :param stats_file: 主日志文件路径（如 ns3ub.stats.log）
        :param sim_id: 组件实例名称（如 ns3ub-0）
        """
        self._stats_file = stats_file
        self._sim_id = sim_id or self.COMPONENT_NAME

        # 调用父类初始化（自动提取 _realtime_dir 和 _final_dir）
        super().__init__(stats_file=stats_file, sim_id=self._sim_id)

        # 初始化 runlog 目录下的日志文件句柄
        self._init_runlog_files()

    def _init_runlog_files(self):
        """
        初始化 runlog 目录下的日志文件句柄。

        解析 PortTrace 和 PacketTrace 文件。
        """
        if not self._realtime_dir:
            logger.debug(f"realtime_dir not set, skip runlog files initialization")
            return

        # PortTrace 文件句柄（支持多个文件）
        self._port_trace_files: List[Tuple[str, int, "mmap.mmap"]] = []
        self._port_trace_last_pos: Dict[str, int] = {}

        # PacketTrace 文件句柄（支持多个文件）
        self._packet_trace_files: List[Tuple[str, int, "mmap.mmap"]] = []
        self._packet_trace_last_pos: Dict[str, int] = {}

        # 初始化 PortTrace 文件
        port_full_pattern = os.path.join(self._realtime_dir, self.PORT_TRACE_PATTERN_GLOB)
        port_files = glob.glob(port_full_pattern)
        for file_path in port_files:
            self._open_trace_file(file_path, self._port_trace_files, self._port_trace_last_pos)

        # 初始化 PacketTrace 文件
        packet_full_pattern = os.path.join(self._realtime_dir, self.PACKET_TRACE_PATTERN_GLOB)
        packet_files = glob.glob(packet_full_pattern)
        for file_path in packet_files:
            self._open_trace_file(file_path, self._packet_trace_files, self._packet_trace_last_pos)

    def _open_trace_file(self, file_path: str, file_list: List, last_pos_dict: Dict):
        """
        打开单个日志文件并添加到文件列表。

        :param file_path: 文件路径
        :param file_list: 文件列表
        :param last_pos_dict: 位置记录字典
        """
        try:
            fd = os.open(file_path, os.O_RDONLY)
            size = os.fstat(fd).st_size
            mm = mmap.mmap(fd, 0, access=mmap.ACCESS_READ) if size > 0 else None
            file_list.append((file_path, fd, mm))
            last_pos_dict[file_path] = 0
            logger.info(f"Opened trace file: {file_path}")
        except Exception as e:
            logger.warning(f"Failed to open trace file {file_path}: {e}")
            if mm is not None:
                mm.close()
            if fd is not None:
                os.close(fd)

    @property
    def component_name(self) -> str:
        """获取组件名称。"""
        return self.COMPONENT_NAME

    def extract_realtime_path(self, log_line: str) -> Optional[str]:
        """
        提取实时指标目录路径。

        返回 runlog 目录路径。

        :param log_line: 日志行内容
        :return: runlog 目录路径
        """
        match = self.RUN_CASE_PATTERN.search(log_line)
        if match:
            case_path = match.group(1).strip()
            return os.path.join(case_path, "runlog")
        return None

    def extract_final_path(self, log_line: str) -> Optional[str]:
        """
        提取最终指标目录路径。

        返回 output 目录路径。

        :param log_line: 日志行内容
        :return: output 目录路径
        """
        match = self.RUN_CASE_PATTERN.search(log_line)
        if match:
            case_path = match.group(1).strip()
            return os.path.join(case_path, "output")
        return None

    def parse_stats_log(self, start_ts: Decimal, end_ts: Decimal) -> tuple:
        """
        解析 stats 日志，提取时间戳范围内的键值对。

        调用父类的 parse_stats_log 实现（内部使用 StatsLogParser）。

        :param start_ts: 起始时间戳（皮秒）
        :param end_ts: 结束时间戳（皮秒）
        :return: (status_flag, entries_iterator) 元组
                 - status_flag: ReadProgressStatus 状态
                 - entries_iterator: 键值对迭代器
        """
        return super().parse_stats_log(start_ts, end_ts)

    def _parse_realtime_impl(self, start_ts: Decimal, end_ts: Decimal, data: dict) -> ReadProgressStatus:
        """
        子类实现钩子：向 data 中添加 ns3ub 特有的实时数据。

        从 runlog 目录解析 PortTrace 和 PacketTrace 数据，并写入 data 字典。

        :param start_ts: 起始时间戳（皮秒）
        :param end_ts: 结束时间戳（皮秒）
        :param data: 数据字典，会被修改，添加 'port_trace' 和 'packet_trace' 键
        :return: ReadProgressStatus 状态
        """
        start_ts_us = float(start_ts) / 1_000_000
        end_ts_us = float(end_ts) / 1_000_000

        port_data = []
        packet_data = []

        # 提取 PortTrace 数据
        port_status = self._extract_port_trace_range(start_ts_us, end_ts_us, port_data)

        # 提取 PacketTrace 数据
        packet_status = self._extract_packet_trace_range(start_ts_us, end_ts_us, packet_data)

        # 综合两个文件的状态
        overall_status = self._combine_status(port_status, packet_status)

        # 将数据写入 data 字典，供基类 parse_realtime 整合
        data["port_trace"] = port_data
        data["packet_trace"] = packet_data

        return overall_status

    def parse_final(self) -> List[Dict]:
        """
        解析最终指标。

        从 output 目录解析最终统计文件（仿真结束后读取）。

        :return: 最终指标列表
        """
        if not self._final_dir:
            logger.warning(f"[{self.component_name}] final_dir not extracted")
            return []

        final_stats_path = os.path.join(self._final_dir, self.FINAL_STATS_FILE)
        if not os.path.exists(final_stats_path):
            return []

        return self._parse_final_csv(final_stats_path)

    def _parse_final_csv(self, file_path: str) -> List[Dict]:
        """
        解析最终指标 CSV 文件。

        :param file_path: CSV 文件路径
        :return: 指标列表
        """
        results = []
        try:
            with open(file_path, "r", encoding="utf-8") as f:
                reader = csv.DictReader(f)
                results = list(reader)
            logger.info(f"Parsed {len(results)} final statistics from {file_path}")
        except Exception as e:
            logger.error(f"Failed to parse final_stats.csv: {e}")
        return results

    def _extract_port_trace_range(
        self, start_ts: float, end_ts: float, results: List
    ) -> ReadProgressStatus:
        """从 PortTrace 文件中提取时间范围内的数据。"""
        if not self._port_trace_files:
            return ReadProgressStatus.PENDING

        has_data = False
        all_files_finished = True

        for idx, (file_path, fd, mm) in enumerate(self._port_trace_files):
            file_finished = self._extract_single_port_file(idx, file_path, fd, mm, start_ts, end_ts, results)
            if mm is None:
                all_files_finished = False
            has_data = has_data or file_finished

        return self._determine_status(all_files_finished, has_data, results)

    def _extract_single_port_file(
        self, idx: int, file_path: str, fd: int, mm, start_ts: float, end_ts: float, results: List
    ) -> bool:
        """
        从单个 PortTrace 文件中提取数据。

        :return: 该文件是否包含数据
        """
        has_data = False

        if mm is None:
            return False

        last_pos = self._port_trace_last_pos.get(file_path, 0)
        mm.seek(last_pos)

        while True:
            line_start_pos = mm.tell()
            line = mm.readline()

            if not line:
                all_files_finished, mm = self._handle_file_growth(idx, file_path, fd, mm, line_start_pos, last_pos)
                if all_files_finished:
                    return has_data
                if mm is None:
                    return has_data
                line = mm.readline()
                if not line:
                    return has_data
                self._port_trace_last_pos[file_path] = line_start_pos
                last_pos = line_start_pos

            match = self.PORT_TRACE_PATTERN.search(line.decode("utf-8", errors="ignore"))
            if not match:
                continue

            has_data = True
            if self._process_port_line(match, start_ts, end_ts, mm, line_start_pos, file_path, results):
                return has_data

        self._port_trace_last_pos[file_path] = mm.tell()
        return has_data

    def _process_port_line(self, match, start_ts: float, end_ts: float, mm, line_start_pos: int,
                           file_path: str, results: List) -> bool:
        """
        处理单行 PortTrace 数据。

        :return: True 如果已处理完当前区间数据（需要停止读取）
        """
        ts_us = float(match.group(1))
        direction = match.group(2)
        port_id = int(match.group(3))
        size = int(match.group(4))

        if ts_us >= end_ts:
            mm.seek(line_start_pos)
            self._port_trace_last_pos[file_path] = line_start_pos
            return True

        if ts_us >= start_ts:
            ts_ps = ts_us * 1_000_000
            results.append((ts_ps, direction, port_id, size))

        return False

    def _combine_status(self, port_status: ReadProgressStatus, packet_status: ReadProgressStatus) -> ReadProgressStatus:
        """
        综合两个文件的状态。

        :param port_status: PortTrace 状态
        :param packet_status: PacketTrace 状态
        :return: 综合状态
        """
        if port_status == ReadProgressStatus.PENDING or packet_status == ReadProgressStatus.PENDING:
            return ReadProgressStatus.PENDING
        elif port_status == ReadProgressStatus.NO_DATA or packet_status == ReadProgressStatus.NO_DATA:
            return ReadProgressStatus.NO_DATA
        elif port_status == ReadProgressStatus.FINISHED and packet_status == ReadProgressStatus.FINISHED:
            return ReadProgressStatus.FINISHED
        else:
            return ReadProgressStatus.NORMAL

    def _determine_status(self, all_files_finished: bool, has_data: bool, results: List) -> ReadProgressStatus:
        """
        根据解析结果确定状态。

        :param all_files_finished: 是否所有文件都已完成解析
        :param has_data: 是否有数据
        :param results: 解析结果列表
        :return: 状态
        """
        if all_files_finished and not has_data:
            return ReadProgressStatus.FINISHED
        elif has_data and not results:
            return ReadProgressStatus.NO_DATA
        elif not has_data:
            return ReadProgressStatus.PENDING
        else:
            return ReadProgressStatus.NORMAL

    def _handle_file_growth(self, idx: int, file_path: str, fd: int, mm, line_start_pos: int, last_pos: int) -> tuple:
        """
        处理文件增长情况。

        :return: (all_files_finished, mm)
        """
        try:
            new_size = os.fstat(fd).st_size
            if new_size > last_pos:
                if mm:
                    mm.close()
                mm = mmap.mmap(fd, 0, access=mmap.ACCESS_READ)
                self._port_trace_files[idx] = (file_path, fd, mm)
                return (False, mm)
        except Exception as e:
            logger.debug(f"Failed to handle file growth for {file_path}: {e}")
            if fd is not None:
                os.close(fd)
        return (True, None)

    def _extract_packet_trace_range(
        self, start_ts: float, end_ts: float, results: List
    ) -> ReadProgressStatus:
        """从 PacketTrace 文件中提取时间范围内的数据。"""
        if not self._packet_trace_files:
            return ReadProgressStatus.PENDING

        has_data = False
        all_files_finished = True

        for idx, (file_path, fd, mm) in enumerate(self._packet_trace_files):
            file_finished = self._extract_single_packet_file(idx, file_path, fd, mm, start_ts, end_ts, results)
            if mm is None:
                all_files_finished = False
            has_data = has_data or file_finished

        return self._determine_status(all_files_finished, has_data, results)

    def _extract_single_packet_file(
        self, idx: int, file_path: str, fd: int, mm, start_ts: float, end_ts: float, results: List
    ) -> bool:
        """
        从单个 PacketTrace 文件中提取数据。

        :return: 该文件是否包含数据
        """
        has_data = False

        if mm is None:
            return False

        last_pos = self._packet_trace_last_pos.get(file_path, 0)
        mm.seek(last_pos)

        # 防止死循环的连续空读计数器
        empty_read_count = 0

        while True:
            line_start_pos = mm.tell()
            line = mm.readline()

            if not line:
                empty_read_count += 1
                if empty_read_count > 1:
                    # 连续空读超过阈值，认为文件已到尾
                    self._packet_trace_last_pos[file_path] = line_start_pos
                    return has_data

                all_files_finished, mm = self._handle_packet_file_growth(
                    idx, file_path, fd, mm, line_start_pos, last_pos
                )
                if all_files_finished:
                    return has_data
                if mm is None:
                    return has_data
                line = mm.readline()
                if not line:
                    self._packet_trace_last_pos[file_path] = line_start_pos
                    return has_data
                self._packet_trace_last_pos[file_path] = line_start_pos
                last_pos = line_start_pos
                empty_read_count = 0

            match = self.PACKET_TRACE_PATTERN.search(line.decode("utf-8", errors="ignore"))
            if not match:
                continue

            has_data = True
            if self._process_packet_line(match, start_ts, end_ts, mm, line_start_pos, file_path, results):
                return has_data

        self._packet_trace_last_pos[file_path] = mm.tell()
        return has_data

    def _process_packet_line(self, match, start_ts: float, end_ts: float, mm, line_start_pos: int,
                             file_path: str, results: List) -> bool:
        """
        处理单行 PacketTrace 数据。

        返回值说明：
        - True: 时间戳 >= end_ts，已越过区间，停止读取
        - False: 时间戳 < start_ts，仍在区间之前，继续读取下一行
        
        :return: True 如果已处理完当前区间数据（需要停止读取）
        """
        ts_us = float(match.group(1))
        event = match.group(2)
        params_str = match.group(3)

        if ts_us >= end_ts:
            mm.seek(line_start_pos)
            self._packet_trace_last_pos[file_path] = line_start_pos
            return True

        if ts_us >= start_ts:
            params = dict(re.findall(r"(\w+): (\d+)", params_str))
            ts_ps = ts_us * 1_000_000
            results.append({
                "timestamp": ts_ps,
                "event": event,
                "task_id": int(params.get("taskId", -1)),
                "port_id": int(params.get("portId", -1)),
                "last_packet": int(params.get("lastPacket", 0)),
            })

        return False

    def _handle_packet_file_growth(self, idx: int, file_path: str, fd: int, mm, 
                                    line_start_pos: int, last_pos: int) -> tuple:
        """
        处理 PacketTrace 文件增长情况。

        :return: (all_files_finished, mm)
        """
        try:
            new_size = os.fstat(fd).st_size
            if new_size > last_pos:
                if mm:
                    mm.close()
                mm = mmap.mmap(fd, 0, access=mmap.ACCESS_READ)
                self._packet_trace_files[idx] = (file_path, fd, mm)
                return (False, mm)
        except Exception as e:
            logger.debug(f"Failed to handle packet file growth for {file_path}: {e}")
            if fd is not None:
                os.close(fd)
        return (True, None)

    def _close(self):
        """关闭所有文件句柄。"""
        if hasattr(self, '_port_trace_files') and self._port_trace_files:
            for file_path, fd, mm in self._port_trace_files:
                self._close_single_file(fd, mm)
            self._port_trace_files = []

        if hasattr(self, '_packet_trace_files') and self._packet_trace_files:
            for file_path, fd, mm in self._packet_trace_files:
                self._close_single_file(fd, mm)
            self._packet_trace_files = []

    def _close_single_file(self, fd, mm):
        """
        关闭单个文件句柄（mmap 和 fd）。

        :param fd: 文件描述符
        :param mm: mmap 对象
        """
        if mm:
            try:
                mm.close()
            finally:
                if fd is not None:
                    os.close(fd)
        elif fd is not None:
            os.close(fd)

    def __enter__(self):
        """上下文管理协议入口。"""
        return self

    def __exit__(self, exc_type, exc_val, exc_tb):
        """上下文管理协议出口，确保资源被正确释放。"""
        self._close()
        return False
