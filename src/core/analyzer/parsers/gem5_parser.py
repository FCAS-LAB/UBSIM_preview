#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
Gem5Parser 模块 - GEM5 组件解析器

解析 GEM5 产生的统计文件：
1. stats.txt (最终指标): m5out/stats.txt 固定列宽格式统计输出
   格式: 指标名(左对齐)  数值(右对齐)  单位  注释

路径说明：
- 实时指标: gem5 无实时指标功能，返回 None
- 最终指标: 从日志中 "m5out dir:" 提取 m5out 目录
"""

import os
import re
from typing import Dict, List, Optional

from src.core.analyzer.parsers.base_parser import BaseParser
from src.core.utils.logger import get_logger

logger = get_logger("gem5_parser")


class Gem5Parser(BaseParser):
    """
    GEM5 组件解析器。

    解析 GEM5 的 stats.txt 固定列宽格式统计文件。
    """

    # 组件名称
    COMPONENT_NAME = "gem5"

    # 固定列宽定义
    COL_NAME_START = 0
    COL_NAME_END = 45
    COL_VALUE_START = 45
    COL_VALUE_END = 65
    COL_UNIT_START = 65
    COL_UNIT_END = 80

    # 注释开始位置
    COL_COMMENT_START = 80

    # 最终指标文件名
    FINAL_STATS_FILE = "stats.txt"

    # 正则模式：从日志行提取 m5out 目录路径
    M5OUT_DIR_PATTERN = re.compile(r"m5out\s+dir:\s*(\S+)")

    def __init__(self, stats_file: str = None, sim_id: str = None):
        """
        初始化 GEM5 解析器。

        :param stats_file: 主日志文件路径（如 gem5.stats.log）
        :param sim_id: 组件实例名称（如 gem5-0）
        """
        self._stats_file = stats_file
        self._sim_id = sim_id or self.COMPONENT_NAME

        # 调用父类初始化（自动提取路径 A/B）
        super().__init__(stats_file=stats_file, sim_id=self._sim_id)

    @property
    def component_name(self) -> str:
        """获取组件名称。"""
        return self.COMPONENT_NAME

    def extract_realtime_path(self, log_line: str) -> Optional[str]:
        """
        提取实时指标目录路径。

        GEM5 无实时指标功能，返回 None。

        :param log_line: 日志行内容
        :return: None
        """
        # GEM5 不支持实时指标
        return None

    def extract_final_path(self, log_line: str) -> Optional[str]:
        """
        从日志行提取最终指标目录路径。

        匹配 "m5out dir: /path/to/m5out" 格式。

        :param log_line: 日志行内容
        :return: m5out 目录路径
        """
        match = self.M5OUT_DIR_PATTERN.search(log_line)
        if match:
            m5out_dir = match.group(1).strip()
            return m5out_dir
        return None

    def parse_final(self) -> List[Dict]:
        """
        解析最终指标。

        解析 m5out/stats.txt 固定列宽格式统计文件。

        :return: 解析后的指标列表
                 每项包含: sim_id, metric_name, value, note
        """
        results = []

        # 使用父类提取的 final_dir
        if not self.final_dir:
            logger.warning(f"[{self.component_name}] final_dir not extracted")
            return results

        stats_path = os.path.join(self.final_dir, self.FINAL_STATS_FILE)
        if not os.path.exists(stats_path):
            logger.warning(f"GEM5 stats file not found: {stats_path}")
            return results

        # 读取并解析文件内容
        try:
            with open(stats_path, "r", encoding="utf-8") as f:
                for stat in self._iter_stats_lines(f):
                    results.append(stat)
        except OSError as e:
            logger.error(f"Failed to open stats file {stats_path}: {e}")
            return results

        logger.info(f"Parsed {len(results)} statistics from {stats_path}")

        return results

    def _iter_stats_lines(self, f):
        """
        迭代解析文件中的有效统计行。

        :param f: 已打开的文件对象
        :yield: 解析后的统计字典
        """
        for line in f:
            stripped = line.strip()
            if not stripped or stripped.startswith("---"):
                continue
            stat = self._parse_stats_line(line)
            if stat:
                yield stat

    def _parse_stats_line(self, line: str) -> Optional[Dict]:
        """
        解析单行 stats.txt 统计行。

        优化逻辑：
        - 使用 split('#', 1) 划分注释，兼容无注释行。
        - 针对 # 前的内容使用 split() 按空白字符切分，第一个元素为指标名，其余全为 Value 列表。
        - 解析数值时兼容百分号等非纯数字格式，无法转换的类型保留原样。
        """
        # 1. 过滤空行或无意义的空白行
        if not line.strip():
            return None

        # 2. 以第一个 # 为界分离前面内容和 Note (兼容没有 # 的行)
        parts = line.split("#", 1)
        front_part = parts[0].strip()
        note = parts[1].strip() if len(parts) > 1 else ""

        # 如果 # 前面没有任何内容（例如当前行是纯注释），跳过
        if not front_part:
            return None

        # 3. 按任意连续空白字符切分前半部分
        elements = front_part.split()
        if len(elements) < 2:
            # 至少需要一个 Metric Name 和一个 Value，否则视为无效统计行
            return None

        full_metric_name = elements[0]
        raw_values = elements[1:]  # 切分后的其余部分全为 Value 列表

        # 4. 解析 sim_id 和 metric_name
        sim_id = self._sim_id
        metric_name = full_metric_name

        # 5. 解析并转换多个 Value
        parsed_values = []
        for val in raw_values:
            val_clean = val.replace(",", "")
            try:
                # 尝试转换为浮点数或整数
                if "." in val_clean:
                    parsed_values.append(float(val_clean))
                else:
                    parsed_values.append(int(val_clean))
            except ValueError:
                # 捕获百分号或其它非数字格式，将其作为字符串保留
                parsed_values.append(val)

        # 打印对齐的统计信息（将 parsed_values 转为字符串适配打印）
        logger.info(f"{sim_id:<10} {metric_name:<80} {str(parsed_values):<25} {note:<10}")

        # 注意：此处的 value 现已被更改为 List 格式。
        return {
            "sim_id": sim_id,
            "metric_name": metric_name,
            "value": parsed_values,
            "note": note,
        }

    def get_supported_metrics(self) -> List[str]:
        """
        获取该 Parser 支持的指标名称列表。

        :return: 指标名称列表
        """
        # 返回常见的 GEM5 指标名称前缀
        return [
            "system.clk_domain.clock",
            "system.cpu.numCycles",
            "system.cpu.committedInsts",
            "system.cpu.committedOps",
            "system.cpu.ipc",
            "system.cpu.cpi",
            "system.mem_ctrls.bytes_read",
            "system.mem_ctrls.bytes_written",
            "system.mem_ctrls.bw_read",
            "system.mem_ctrls.bw_write",
        ]