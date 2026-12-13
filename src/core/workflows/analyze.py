#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
Analyze 工作流模块 - 仿真日志分析入口

提供 run_analyze 函数，支持：
- 多线程并行处理多个日志文件
- 组件化 Parser 架构（ns3ub、gem5、ramulator）
"""

import os
from concurrent.futures import ThreadPoolExecutor, as_completed
from datetime import datetime
from pathlib import Path
from typing import List

from src.core.analyzer.analyzer import Analyzer
from src.core.utils.constant import constant
from src.core.utils.logger import get_logger

logger = get_logger("workflows.analyze")


def _get_latest_logs_dir(base_dir: str | Path = constant.LOG_DIR) -> Path:
    """
    获取logs目录下最新创建的日志目录（排除build开头的目录）。

    :param base_dir: 日志根目录路径，默认使用配置的外部日志目录
    :return: 最新目录的Path对象，如果不存在则返回None
    """
    logs_path = Path(base_dir)
    if not logs_path.exists():
        return None

    # 过滤掉 build 开头的目录
    subdirs = [d for d in logs_path.iterdir() if d.is_dir() and not d.name.startswith("build")]
    if not subdirs:
        return None

    latest_dir = max(subdirs, key=lambda d: d.name)
    return Path(latest_dir)


def _get_default_input_directory() -> Path:
    """
    获取默认的输入目录。

    :return: 默认路径，如不存在则抛异常
    """
    input_dir = _get_latest_logs_dir()
    if input_dir is None:
        raise FileNotFoundError(f"Expected logs directory structure: {constant.LOG_DIR}/<timestamp_folder>/")
    return input_dir


def _get_default_report_name(report_name: str = None) -> str:
    """
    获取默认的报告名称。

    :param report_name: 报告名称字符串
    :return: 报告名称字符串，格式为 report_<timestamp>
    """
    if report_name is not None:
        return report_name

    timestamp = datetime.utcnow().strftime(constant.TIMESTAMP_FORMAT)
    report_name = f"report_{timestamp}"
    return report_name


def _resolve_input_dir(input_dir: Path) -> Path:
    """
    解析输入目录路径，若未指定则自动定位最新日志目录。

    :param input_dir: 输入目录路径，为None时自动定位
    :return: 解析后的路径
    """
    if input_dir is None:
        input_dir = _get_default_input_directory()
    else:
        input_dir = Path(input_dir)
    return input_dir


def _print_report_header():
    """
    打印报告的统一表头。
    """
    logger.info("=" * 100)
    logger.info(f"{'UBSIM Analysis Report': ^100}")
    logger.info("=" * 100)
    logger.info(f"{'Sim ID':<12} {'Metric Name':<39} {'Value':>12} {'Unit':>7} {'Start Time':>12} {'End Time':>12}")
    logger.info("-" * 100)


def _get_all_log_files(input_dir: str, simulator: list[str]) -> list[str]:
    """
    获取目录下所有匹配的日志文件。

    :param input_dir: 输入目录路径
    :param simulator: 仿真器名称列表
    :return: 匹配的日志文件列表
    """
    all_files = os.listdir(input_dir)

    log_files = [f for f in all_files if any(f.startswith(sim) for sim in simulator) and f.endswith(constant.STATS_LOG_SUFFIX)]
    return log_files




def _process_single_log_file(
    input_dir: Path,
    log_file_name: str,
    rate: str,
    simulator: str
) -> None:
    """
    处理单个日志文件（供多线程调用）。

    :param input_dir: 输入目录路径
    :param log_file_name: 日志文件名
    :param rate: 统计时间窗口大小
    :param simulator: 仿真器名称（用于自动选择 Parser）
    """
    log_file_prefix = log_file_name.replace(constant.STATS_LOG_SUFFIX, "")
    log_file = str(input_dir / log_file_name)

    # Parser 从 stats_file 自动提取路径 A/B
    output_dir = input_dir / "reports"
    output_dir.mkdir(exist_ok=True)
    output_file_name = f"report_{log_file_prefix}"
    timestamp = datetime.utcnow().strftime(constant.TIMESTAMP_FORMAT)
    output_file = str(output_dir / f"{output_file_name}_{timestamp}")

    analyzer = Analyzer(
        log_file=log_file,
        output_file_path=output_file,
        log_file_prefix=log_file_prefix,
        rate=rate,
        simulator=simulator
    )
    analyzer.run()
    end_txt = f"{log_file_prefix} Analysis complete!"
    logger.info(f"{end_txt:=^100}")


def run_analyze(
    input_dir: str,
    rate: str,
    simulators: List[str]
):
    """
    分析器命令行工具的入口点。每次分析针对的是某一次的仿真日志。

    支持组件化 Parser：
    - 通过 -s 参数指定仿真器（ns3ub、gem5、ramulator）
    - 自动根据仿真器类型选择对应的 Parser

    使用示例：
        # 分析 ns3ub 日志
        python analyze.py -i logs/20240101 -r 1000000ps -s ns3ub

        # 分析 GEM5 日志
        python analyze.py -i logs/20240101 -r 1000000ps -s gem5

        # 分析 RAMULATOR 日志
        python analyze.py -i logs/20240101 -r 1000000ps -s ramulator

    :param input_dir: 输入目录路径
    :param rate: 统计时间窗口大小
    :param simulators: 仿真器名称列表
    """
    input_dir = _resolve_input_dir(input_dir)
    log_file_names = _get_all_log_files(str(input_dir), simulators)

    _print_report_header()

    def _extract_simulator_from_filename(log_file_name: str) -> str:
        """
        从日志文件名中提取仿真器名称。

        例如：gem5-1.stats.log -> gem5, ns3ub-0.stats.log -> ns3ub

        :param log_file_name: 日志文件名
        :return: 仿真器名称
        """
        # 移除后缀
        prefix = log_file_name.replace(constant.STATS_LOG_SUFFIX, "")
        # 从最后一个 - 分割，得到仿真器名称（去掉序号）
        # 例如 gem5-1 -> ['gem5', '1'] -> 'gem5'
        # 例如 ns3ub -> 保持不变（文件名格式需包含 '-' 分隔符）
        if '-' in prefix:
            parts = prefix.rsplit('-', 1)
            if len(parts) == 2 and parts[1].isdigit():
                return parts[0]
        return prefix

    with ThreadPoolExecutor() as executor:
        future_to_log = {
            executor.submit(
                _process_single_log_file,
                input_dir,
                log_file_name,
                rate,
                _extract_simulator_from_filename(log_file_name)
            ): log_file_name
            for log_file_name in log_file_names
        }

        for future in as_completed(future_to_log):
            log_file_name = future_to_log[future]
            try:
                future.result()
            except Exception as exc:
                logger.warning(f"An exception occurred when using {log_file_name}, detail: {exc}")
