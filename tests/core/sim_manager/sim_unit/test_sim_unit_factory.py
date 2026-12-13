#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
"""

import os
import unittest
from pathlib import Path

from src.core.sim_manager.sim_unit.local import LocalSimUnit
from src.core.sim_manager.sim_unit.remote import RemoteSimUnit
from src.core.sim_manager.sim_unit.sim_unit_factory import SimUnitFactory
from src.core.config_manager.config_models import SimulatorsConfig, SimInfo


class TestSimUnitFactory(unittest.TestCase):
    def setUp(self):
        self.run_dir = Path("/tmp/test_run")
        # 确保目录存在
        os.makedirs(self.run_dir, exist_ok=True)

        self.config_obj = SimulatorsConfig()
        self.config_obj.append_simulator_instance(SimInfo(name="local_task", ip=""))
        self.config_obj.append_simulator_instance(SimInfo(name="remote_task", ip="1.1.1.1"))

    def test_create_sim_units(self):

        units = SimUnitFactory.create_sim_units(self.config_obj, self.run_dir)

        # 断言逻辑
        self.assertEqual(len(units), 2)
        self.assertIsInstance(units[0], LocalSimUnit)
        self.assertIsInstance(units[1], RemoteSimUnit)

        # 验证路径生成是否正确
        self.assertEqual(units[0].stdout_path, self.run_dir / "local_task.stdout.log")
        self.assertEqual(units[1].stderr_path, self.run_dir / "remote_task.stderr.log")
