#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
StatsLogParser 模块 - 仿真统计日志解析器

该模块提供日志文件解析功能，支持：
1. 使用内存映射（mmap）高效读取大文件
2. 按时间戳范围提取日志数据
3. 增量读取正在写入的日志文件（支持仿真实时分析）
4. 解析日志行为键值对格式

日志文件格式示例：
    ts=0 len=8 op=write reqId=1 type=TX
    ts=100 len=8 op=read reqId=2 type=RX-stats: ...
"""

import os
import re
from decimal import Decimal
from enum import Enum, auto

import mmap

from src.core.utils.logger import get_logger

logger = get_logger("log_parser")


class ReadProgressStatus(Enum):
    """
    日志文件的解析状态。
    """

    # 文件已经读完
    FINISHED = auto()

    # 文件读至末尾，但没有找到时间戳范围，需要阻塞等待
    PENDING = auto()

    # 文件扫描时，找到了指定时间戳范围
    NORMAL = auto()

    # 当前时间区间内已无数据（已跳过），可以往后推进时间
    NO_DATA = auto()


class StatsLogParser:
    """
    仿真日志解析器，支持增量读取和时间戳范围提取。
    """

    def __init__(self, file_path: str, simulator: str = None):
        """
        初始化日志解析器。

        :param file_path: 日志文件路径
        :param simulator: 仿真器名称（用于日志输出）
        """
        self._file_path = file_path
        self._simulator = simulator

        if not os.path.exists(file_path):
            logger.warning(f"[{simulator or 'unknown'}] StatsLogParser file not found: {file_path}")
            self._fd = None
            self._size = 0
            self._mm = None
        else:
            self._fd = os.open(file_path, os.O_RDONLY)
            self._size = os.fstat(self._fd).st_size
            self._mm = mmap.mmap(self._fd, 0, access=mmap.ACCESS_READ) if self._size > 0 else None

        # 行号
        self._last_pos = 0
        self._curr_line_no = 0

        # 以下内容用于匹配内容，与仿真器日志格式相匹配
        self._ts_prefix = b"ts="
        self._stop_signals = [b"Simulation execution completed"]
        self._stats_pattern = re.compile(r'([a-zA-Z0-9_-]+)-stats:\s+(.*)')

    def _try_refresh_on_eof(self) -> bool:
        """
        尝试在文件末尾刷新内存映射，用于读取正在写入的文件。

        :return: 如果文件大小发生变化返回True，否则返回False
        """
        if self._fd is None:
            return False

        new_size = os.fstat(self._fd).st_size
        if new_size > self._size:
            if self._mm:
                self._mm.close()
            self._mm = mmap.mmap(self._fd, 0, access=mmap.ACCESS_READ)
            self._size = new_size
            return True
        return False

    def _parse_line(self, line: str) -> dict:
        """
        解析单行日志，提取键值对。

        :param line: 日志行字符串
        :return: 包含所有键值对的字典，如果行不符合格式返回None
        """
        match = self._stats_pattern.search(line)
        if not match:
            return {}

        kv_string = match.group(2)

        # 2. 通用匹配所有的 key=value
        kv_pairs = dict(re.findall(r'(\w+)=([^\s]+)', kv_string))

        return kv_pairs

    def parse_lines(self, content: str) -> list:
        """
        解析多行日志内容。

        :param content: 日志内容字符串
        :return: 解析后的键值对字典列表
        """
        if not content:
            return []
        lines = content.splitlines()
        entries = []
        for line in lines:
            entries.append(self._parse_line(line))
        return entries

    def extract_range(self, start_ts: Decimal, end_ts: Decimal):
        """
        提取指定时间戳范围内的日志数据。调用该方法时，可能会出现以下几种情况：
        如果读到结束的标志符，那么 is_finish 会返回True
        读到文件末尾，没有找到 start_ts <= ts < end_ts，那么 should_wait 返回 True；如果找到，那么正常返回content, should_wait 返回 False

        :param start_ts: 起始时间戳（皮秒）
        :param end_ts: 结束时间戳（皮秒）
        :return:
             status_flag: 文件读取的状态
             content: 时间范围内的日志内容
        """
        results = []
        status_flag = ReadProgressStatus.NORMAL

        # 文件为空或不存在的情况下，需要阻塞
        if not self._mm and not self._try_refresh_on_eof():
            status_flag = ReadProgressStatus.PENDING
            return status_flag, ""

        self._mm.seek(self._last_pos)
        has_data = False

        while True:
            line_start_pos = self._mm.tell()
            line = self._mm.readline()

            # 1. 处理文件末尾（EOF）逻辑
            if not line:
                if not self._try_refresh_on_eof():
                    status_flag = ReadProgressStatus.PENDING
                    break

                # 刷新后尝试重读
                self._mm.seek(line_start_pos)
                line = self._mm.readline()
                if not line:
                    # 文件刷新成功但仍然没有新内容，需要等待
                    status_flag = ReadProgressStatus.PENDING
                    break
                # 文件有更新，更新_last_pos为刷新后的位置
                self._last_pos = line_start_pos

            self._curr_line_no += 1

            # 终止信号拦截
            if any(sig in line for sig in self._stop_signals):
                self._last_pos = self._mm.tell()
                status_flag = ReadProgressStatus.FINISHED
                break


            # 时间戳解析
            ts_idx = line.find(self._ts_prefix)
            if ts_idx == -1:
                continue

            has_data = True

            try:
                # 提取数值
                ts_val = int(line[ts_idx + 3:].split(b' ', 1)[0])
            except (ValueError, IndexError):
                continue

            if ts_val >= end_ts:
                self._last_pos = line_start_pos
                break

            if ts_val >= start_ts:
                results.append(line)

        if status_flag != ReadProgressStatus.FINISHED and has_data and not results:
            # 当前时间范围没有数据，但是未来的时间存在数据，返回NO_DATA
            status_flag = ReadProgressStatus.NO_DATA
        content = b"".join(results).decode('utf-8', errors='ignore')
        return status_flag, content

    def _close(self):
        """
        关闭文件描述符和内存映射。
        """
        if hasattr(self, '_mm') and self._mm:
            try:
                self._mm.close()
            except Exception as e:
                logger.warning(f"Memory map close error: {e}")
            self._mm = None
        if hasattr(self, '_fd') and self._fd is not None:
            try:
                os.close(self._fd)
            except OSError as e:
                logger.warning(f"File descriptor close error: {e}")
            self._fd = None

    def __del__(self):
        """
        析构函数，确保资源被正确释放。
        """
        self._close()