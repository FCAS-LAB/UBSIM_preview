#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
"""
import unittest
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from unittest.mock import MagicMock, patch, call
from src.core.sim_manager.sim_manager import SimManager


class TestSimManager(unittest.TestCase):
    def setUp(self):
        # 模拟 constant 避免路径依赖
        self.patcher_const = patch('src.core.sim_manager.sim_manager.constant')
        self.mock_const = self.patcher_const.start()
        self.mock_const.WAIT_RETRY_TIME_INTERVAL = 0.01

        # 模拟 SimUnitFactory
        self.patcher_factory = patch('src.core.sim_manager.sim_manager.SimUnitFactory')
        self.mock_factory = self.patcher_factory.start()

        # 创建一组模拟的 SimUnit
        self.mock_units = [MagicMock(name=f"unit_{i}") for i in range(2)]
        self.mock_factory.create_sim_units.return_value = self.mock_units

        # 准备初始化参数
        self.fake_run_dir = MagicMock(spec=Path)
        self.fake_config = "fake_config.json"

        # 实例化被测对象 (修复：传入两个参数)
        self.manager = SimManager(self.fake_config, self.fake_run_dir)

    def tearDown(self):
        self.patcher_const.stop()
        self.patcher_factory.stop()

    def test_init(self):
        """测试初始化是否正确调用工厂类"""
        # 修复：代码中 init 并没有创建目录，而是由 Factory 使用 run_dir
        self.mock_factory.create_sim_units.assert_called_once_with(
            self.fake_config, self.fake_run_dir
        )
        self.assertEqual(len(self.manager.sim_units), 2)

    def test_is_master_all_finished(self):
        """测试主仿真器状态检测逻辑"""
        # 设置：unit[0] 是 master 且正在运行
        self.mock_units[0].is_master.return_value = True
        self.mock_units[0].is_alive.return_value = True
        self.assertFalse(self.manager.is_master_all_finished())

        # 设置：unit[0] 是 master 但已结束 (is_alive=False)
        # unit[1] 不是 master
        self.mock_units[0].is_alive.return_value = False
        self.mock_units[1].is_master.return_value = False
        # 修复：逻辑上此时所有 Master 都已不存活，应返回 True
        self.assertTrue(self.manager.is_master_all_finished())

    def test_start_all_sims(self):
        """测试是否启动了所有单元"""
        self.manager.start_all_sims()
        for unit in self.mock_units:
            unit.start.assert_called_once()

    def test_start_all_sims_uses_thread_pool(self):
        """测试启动所有仿真器使用了 ThreadPoolExecutor 并行化"""
        with patch('src.core.sim_manager.sim_manager.ThreadPoolExecutor',
                   wraps=ThreadPoolExecutor) as mock_pool_cls:
            self.manager.start_all_sims()
            mock_pool_cls.assert_called_once_with(max_workers=len(self.mock_units))

    def test_start_all_sims_exception_propagation(self):
        """测试启动失败时异常正确传播"""
        self.mock_units[1].start.side_effect = RuntimeError("Simulator crashed")

        with self.assertRaises(RuntimeError) as ctx:
            self.manager.start_all_sims()

        self.assertIn("Failed to start", str(ctx.exception))
        self.assertIn("1 simulator(s)", str(ctx.exception))

    def test_start_all_sims_multiple_failures(self):
        """测试多个仿真器启动失败时，所有失败信息都被收集并报告"""
        self.mock_units[0].start.side_effect = RuntimeError("Crash A")
        self.mock_units[1].start.side_effect = RuntimeError("Crash B")

        with self.assertRaises(RuntimeError) as ctx:
            self.manager.start_all_sims()

        error_msg = str(ctx.exception)
        self.assertIn("Failed to start 2 simulator(s)", error_msg)
        self.assertIn("Crash A", error_msg)
        self.assertIn("Crash B", error_msg)

    def test_start_all_sims_partial_failure_all_started(self):
        """测试部分仿真器启动失败时，所有仿真器仍会被尝试启动"""
        self.mock_units[1].start.side_effect = RuntimeError("Simulator crashed")

        with self.assertRaises(RuntimeError):
            self.manager.start_all_sims()

        # 即使 unit[1] 失败，unit[0] 也应被启动
        self.mock_units[0].start.assert_called_once()
        self.mock_units[1].start.assert_called_once()

    @patch('src.core.sim_manager.sim_manager.time.sleep', return_value=None)
    def test_wait_until_all_masters_finished(self, mock_sleep):
        """测试循环等待逻辑"""
        with patch.object(SimManager, 'is_master_all_finished') as mock_check:
            # 模拟前两次检查没结束，第三次结束
            mock_check.side_effect = [False, False, True]
            self.manager.wait_until_all_masters_finished()
            self.assertEqual(mock_check.call_count, 3)
            self.assertEqual(mock_sleep.call_count, 2)

    def test_stop_all_sims(self):
        """测试停止所有存活的单元"""
        # unit0: 初始存活 -> terminate后停止
        # _stop_simulator 中 is_alive 被调用3次: 初始检查True, terminate后检查False, still_alive检查False
        self.mock_units[0].is_alive.side_effect = [True, False, False]
        # unit1: 初始就不存活
        # _stop_simulator 中 is_alive 被调用1次: 初始检查False (直接返回)
        self.mock_units[1].is_alive.return_value = False

        self.manager.stop_all_sims()

        self.mock_units[0].terminate.assert_called_once()
        self.mock_units[1].terminate.assert_not_called()
        # 确保没有触发 kill
        self.mock_units[0].kill.assert_not_called()

    def test_stop_all_sims_force_kill(self):
        """测试停止时 terminate 后仍存活则触发 kill"""
        # unit0: 初始存活 -> terminate后仍存活 -> kill后停止
        # _stop_simulator 中 is_alive 被调用3次: 初始检查True, terminate后检查True, kill后检查False
        self.mock_units[0].is_alive.side_effect = [True, True, False]
        # unit1: 初始就不存活
        self.mock_units[1].is_alive.return_value = False

        self.manager.stop_all_sims()

        self.mock_units[0].terminate.assert_called_once()
        self.mock_units[0].kill.assert_called_once()

    def test_stop_all_sims_uses_thread_pool(self):
        """测试停止所有仿真器使用了 ThreadPoolExecutor 并行化"""
        # 所有单元都已停止，不需要 terminate/kill
        for unit in self.mock_units:
            unit.is_alive.return_value = False

        with patch('src.core.sim_manager.sim_manager.ThreadPoolExecutor',
                   wraps=ThreadPoolExecutor) as mock_pool_cls:
            self.manager.stop_all_sims()
            mock_pool_cls.assert_called_once_with(max_workers=len(self.mock_units))

    def test_stop_all_sims_still_alive_after_stop(self):
        """测试停止后仿真器仍存活时抛出 RuntimeError"""
        # unit0: 初始存活 -> terminate后仍存活 -> kill后仍存活
        # _stop_simulator 中 is_alive 被调用3次: 初始检查True, terminate后检查True, kill后检查True
        self.mock_units[0].is_alive.side_effect = [True, True, True]
        self.mock_units[1].is_alive.return_value = False

        with self.assertRaises(RuntimeError) as ctx:
            self.manager.stop_all_sims()

        error_msg = str(ctx.exception)
        self.assertIn("Failed to stop", error_msg)
        self.assertIn("1 simulator(s)", error_msg)
        self.assertIn(str(self.mock_units[0].sim_info.name), error_msg)

    def test_cleanup(self):
        """测试清理流程：调用所有单元的 cleanup"""
        self.manager.cleanup()

        # 检查是否所有单元都执行了各自的 cleanup
        for unit in self.mock_units:
            unit.cleanup.assert_called_once()

    def test_cleanup_uses_thread_pool(self):
        """测试清理操作使用了 ThreadPoolExecutor 并行化"""
        with patch('src.core.sim_manager.sim_manager.ThreadPoolExecutor',
                   wraps=ThreadPoolExecutor) as mock_pool_cls:
            self.manager.cleanup()
            mock_pool_cls.assert_called_once_with(max_workers=len(self.mock_units))

    def test_cleanup_exception_tolerance(self):
        """测试清理时单个单元异常不影响其他单元"""
        self.mock_units[0].cleanup.side_effect = RuntimeError("Cleanup failed")

        # 不应抛出异常
        self.manager.cleanup()

        # unit0 和 unit1 都应被尝试 cleanup
        self.mock_units[0].cleanup.assert_called_once()
        self.mock_units[1].cleanup.assert_called_once()

    @patch('src.core.gm_gw.runtime.GmGwRuntime')
    def test_run_gm_gw_controlled_uses_runtime(self, mock_runtime_cls):
        """测试 GM/GW 运行路径会复用 SimManager 已创建的 SimUnit。"""
        mock_runtime = mock_runtime_cls.return_value
        mock_runtime.run.return_value = ["step"]

        result = self.manager.run_gm_gw_controlled()

        mock_runtime_cls.assert_called_once_with(self.fake_config, self.mock_units)
        mock_runtime.run.assert_called_once()
        mock_runtime.close.assert_called_once()
        self.assertEqual(result, ["step"])
