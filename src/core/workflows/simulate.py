#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
import os
import shutil

from src.core.config_manager.config_compiler import ConfigCompiler
from src.core.sim_manager.sim_manager import SimManager
from src.core.utils.constant import constant
from src.core.utils.logger import get_logger

logger = get_logger("simulate")


def compile_config(simulators_config_file: str) -> ConfigCompiler:
    """
    编译用户输入的配置文件。

    :param simulators_config_file: 配置文件路径
    :return: ConfigCompiler 实例，包含编译后的仿真器组件信息
    """
    if not os.path.exists(simulators_config_file):
        raise FileNotFoundError(f"Input file not found: {simulators_config_file}")

    logger.info(f"Compiling topology from: {simulators_config_file}")
    compiler = ConfigCompiler(simulators_config_file)
    compiler.compile()

    return compiler


def run_simulate(simulators_config_file: str):
    """
    仿真运行流程：编译配置 -> 启动仿真器 -> 等待完成 -> 清理资源。

    :param simulators_config_file: 配置文件路径
    """
    logger.info(f"Log directory: {constant.CUR_LOG_DIR}")

    compiler = compile_config(simulators_config_file)
    simulators_config = compiler.output_data
    socket_dir = compiler.socket_dir

    manager = SimManager(simulators_config, constant.CUR_LOG_DIR)
    try:
        manager.start_all_sims()
        manager.wait_until_all_masters_finished()
    finally:
        manager.stop_all_sims()
        manager.cleanup()

    cleanup_socket_dir(socket_dir)

    logger.info(f"done running simulators")


def cleanup_socket_dir(socket_dir: str):
    """
    清理临时 socket 目录。

    :param socket_dir: socket 子目录路径
    """
    if os.path.exists(socket_dir):
        try:
            shutil.rmtree(socket_dir)
            logger.info(f"Cleaned up socket directory: {socket_dir}")
        except Exception as e:
            logger.warning(f"Failed to cleanup socket directory: {e}")
