#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
仿真单元工厂
"""
from pathlib import Path

from src.core.sim_manager.sim_unit.base import SimUnit
from src.core.sim_manager.sim_unit.local import LocalSimUnit
from src.core.sim_manager.sim_unit.remote import RemoteSimUnit
from src.core.config_manager.config_models import SimulatorsConfig
from src.core.utils.constant import constant


class SimUnitFactory:

    @staticmethod
    def create_sim_units(simulators_config: SimulatorsConfig, run_dir: Path) -> list[SimUnit]:
        """
        静态方法，用于创建仿真单元。
        :param simulators_config: 配置对象
        :param run_dir: 运行时文件产生的路径
        :return: list[SimUnit]: 返回一个SimUnit对象的列表。
        """
        # 1 组装实例
        instances = simulators_config.simulator_instances
        sim_units = []
        for sim_info in instances:
            instance_name = sim_info.name
            stdout_path = run_dir / f"{instance_name}{constant.STDOUT_LOG_SUFFIX}"
            stderr_path = run_dir / f"{instance_name}{constant.STDERR_LOG_SUFFIX}"
            stats_path = run_dir / f"{instance_name}{constant.STATS_LOG_SUFFIX}"

            # 创建仿真单元实例，传入统计日志文件路径用于分离统计信息
            if sim_info.ip:
                sim_units.append(
                    RemoteSimUnit(sim_info, stdout_path=stdout_path, stderr_path=stderr_path, stats_path=stats_path))
            else:
                sim_units.append(
                    LocalSimUnit(sim_info, stdout_path=stdout_path, stderr_path=stderr_path, stats_path=stats_path))
        return sim_units
