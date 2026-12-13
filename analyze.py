#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
import argparse
from pathlib import Path
from src.core.utils.logger import setup_logging
from src.core.workflows.analyze import run_analyze

if __name__ == "__main__":
    setup_logging(log_to_file=False, keep_original=True)

    parser = argparse.ArgumentParser(description="UBSIM Analyzer module")
    parser.add_argument('-i', '--input-dir', type=str, default=None, required=False,
                        help='Directory containing log files (default: latest folder under UBSIM_LOG_ROOT).')
    parser.add_argument('-r', '--rate', type=str, default="1000000ps", required=False,
                        help='Time window size for periodic statistics (default: 1000000ps).')
    parser.add_argument('-s', '--simulator', type=str, nargs='+', required=True,
                        help='The simulator(s) to deal with (ns3ub, gem5, ramulator). Use "all" to analyze all simulators.')
    args = parser.parse_args()

    if args.input_dir is None:
        from src.core.workflows.analyze import _get_latest_logs_dir
        input_dir = _get_latest_logs_dir()
        if input_dir is None:
            from src.core.utils.constant import constant
            raise FileNotFoundError(f"Expected logs directory structure: {constant.LOG_DIR}/<timestamp_folder>/")
        args.input_dir = str(input_dir)
    else:
        args.input_dir = str(Path(args.input_dir).resolve())

    # 处理 all 选项：解析所有支持的仿真器
    simulator_list = args.simulator
    if "all" in simulator_list:
        # 检查是否同时指定了 'all' 和其他仿真器名称
        other_simulators = [s for s in simulator_list if s != "all"]
        if other_simulators:
            raise ValueError(
                f"'all' cannot be used with other simulator names. "
                f"Got: {simulator_list}. Use 'all' alone or specify simulators individually."
            )
        simulator_list = ["ns3ub", "gem5", "ramulator"]

    # base_dir 现在由各 Parser 自动从日志中检测，不再需要命令行参数
    run_analyze(args.input_dir, args.rate, simulator_list)
