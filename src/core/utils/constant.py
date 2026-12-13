#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
该文件定义了常量类，用于管理项目中的全局常量。
"""
from dataclasses import dataclass
from datetime import datetime
from pathlib import Path
import os
from rich.console import Console


@dataclass(frozen=True)
class Constant:
    """
    常量类，用于存储项目中的全局常量。
    """
    # 项目根目录
    BASE_DIR = Path(__file__).resolve().parent.parent.parent.parent

    # 目录名称
    LOG_DIR_NAME = "logs"
    REPORTS_DIR_NAME = "reports"

    # Log日志输出目录，包括仿真器日志和Manager日志
    WORKSPACE = Path(os.environ.get("UBSIM_WORKSPACE", str(Path.home() / "UBSIM_Workspace"))).expanduser().resolve()
    LOG_DIR = Path(os.environ.get("UBSIM_LOG_ROOT", str(WORKSPACE / LOG_DIR_NAME))).expanduser().resolve()

    # 时间戳格式
    TIMESTAMP_FORMAT = "%Y%m%d_%H%M%S"
    TIMESTAMP_FORMAT_WITH_MICRO = "%Y%m%d_%H%M%S_%f"

    _timestamp = datetime.utcnow().strftime(TIMESTAMP_FORMAT_WITH_MICRO)
    CUR_LOG_DIR = LOG_DIR / _timestamp

    # 根临时目录，用于存放socket等对文件路径长度要求严格的文件
    ROOT_TMP_DIR = "/tmp"
    # 临时存放socket的目录
    DEFAULT_SOCKET_DIR = Path(ROOT_TMP_DIR) / "ubsim-socket"

    # LOG日志等级
    LOG_LEVEL = "INFO"
    CONSOLE_LOG_LEVEL = "INFO"
    FILE_LOG_LEVEL = "DEBUG"

    # 等待时间间隔
    WAIT_RETRY_TIME_INTERVAL = 1

    # 传递给仿真器的环境变量名称
    SIM_ENV_KEY = "UBSIM_PORTS"

    # Socket路径最大长度
    MAX_SOCKET_PATH_LEN = 104

    ANALYZER_RETRY_TIMES = 3

    ANALYZER_RETRY_INTERVAL = 3

    SIMULATOR_TIME_UNIT = "ps"

    # 主机默认配置
    DEFAULT_HOST_PORT = 22
    DEFAULT_HOST_USERNAME = "root"
    DEFAULT_HOST_PASSWORD = ""

    # 通道模式
    CHANNEL_MODE_BIND = "bind"
    CHANNEL_MODE_CONNECT = "connect"

    # 端口名称前缀
    PORT_NAME_PREFIX = "mem-"

    # Socket文件后缀
    SOCKET_FILE_SUFFIX = ".sock"

    # 日志文件后缀
    STDOUT_LOG_SUFFIX = ".stdout.log"
    STDERR_LOG_SUFFIX = ".stderr.log"
    STATS_LOG_SUFFIX = ".stats.log"

    # 统计信息标记
    STATS_MARKER = "-stats"

    # 线程等待超时（秒），该时间不能过小，否则读取文件流在工作时，若句柄已关闭，引发Error
    THREAD_JOIN_TIMEOUT = 10

    console = Console()


# 使用实例，方便后续配置读取覆盖
constant = Constant()
