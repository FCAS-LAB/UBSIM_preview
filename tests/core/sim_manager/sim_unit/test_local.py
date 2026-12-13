#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
"""
import os
import signal
import unittest
from pathlib import Path
from unittest.mock import MagicMock, patch, mock_open

from src.core.sim_manager.sim_unit.local import LocalSimUnit
from src.core.utils.constant import constant


class TestLocalSimUnit(unittest.TestCase):

    def setUp(self):
        # 准备 Mock 数据
        self.sim_info = MagicMock()
        self.sim_info.binary = "python3"
        self.sim_info.binary_args = ["--version"]
        # 修改点：将字符串改为字典
        self.sim_info.env = {
            "TEST_ENV_VAR": "1",
            constant.SIM_ENV_KEY: "8080"
        }
        self.sim_info.log_to_console = False

        self.stdout_path = Path("stdout.log")
        self.stderr_path = Path("stderr.log")
        self.stats_path = Path("stats.log")

        # 实例化对象并 Mock 其 logger 避免输出
        self.unit = LocalSimUnit(self.sim_info, self.stdout_path, self.stderr_path, self.stats_path)
        self.unit.logger = MagicMock()

    @patch("subprocess.Popen")
    @patch("builtins.open", new_callable=mock_open)
    def test_start_no_console(self, mock_file, mock_popen):
        """测试不开启控制台镜像时的启动逻辑"""
        mock_proc = MagicMock(pid=12345)
        mock_popen.return_value = mock_proc

        self.unit.start()

        # 验证 Popen 参数
        mock_popen.assert_called_once()
        args, kwargs = mock_popen.call_args
        self.assertEqual(args[0], ["python3", "--version"])
        self.assertIn(constant.SIM_ENV_KEY, kwargs["env"])  # 假设 constant 定义
        # 统一使用 _start_with_log 后，无论是否开启控制台镜像，都会创建两个线程
        self.assertIsNotNone(self.unit.stdout_thread)
        self.assertIsNotNone(self.unit.stderr_thread)

    @patch("subprocess.Popen")
    @patch("threading.Thread")
    @patch("builtins.open", new_callable=mock_open)
    def test_start_with_console(self, mock_file, mock_thread, mock_popen):
        """测试开启控制台镜像时的启动逻辑"""
        self.sim_info.log_to_console = True
        mock_proc = MagicMock(pid=12345, stdout=[], stderr=[])
        mock_popen.return_value = mock_proc

        self.unit.start()

        # 验证是否创建了 2 个 Tee 线程
        self.assertEqual(mock_thread.call_count, 2)
        mock_thread.return_value.start.assert_called()

    @unittest.skipIf(os.name == 'nt', "os.killpg not available on Windows")
    @patch("os.getpgid")
    @patch("os.killpg")
    def test_terminate_with_pgid(self, mock_killpg, mock_getpgid):
        """测试通过进程组 ID 发送 SIGTERM"""
        self.unit.sim_process = MagicMock(pid=100)
        mock_getpgid.return_value = 200

        self.unit.terminate()

        mock_killpg.assert_called_once_with(200, signal.SIGTERM)
        self.unit.sim_process.wait.assert_called_once_with(timeout=5)

    @unittest.skipIf(os.name == 'nt', "os.killpg not available on Windows")
    @patch("os.getpgid")
    @patch("os.killpg")
    def test_kill_logic(self, mock_killpg, mock_getpgid):
        """测试强制杀进程发送 SIGKILL"""
        self.unit.sim_process = MagicMock(pid=100)
        mock_getpgid.return_value = 200

        self.unit.kill()

        mock_killpg.assert_called_once_with(200, signal.SIGKILL)

    def test_is_alive(self):
        """测试进程状态检查"""
        self.unit.sim_process = MagicMock()

        self.unit.sim_process.poll.return_value = None
        self.assertTrue(self.unit.is_alive())

        self.unit.sim_process.poll.return_value = 0
        self.assertFalse(self.unit.is_alive())

    def test_cleanup(self):
        """测试资源释放逻辑"""
        self.unit.stdout_handle = MagicMock()
        self.unit.stderr_handle = MagicMock()
        self.unit.stats_handle = MagicMock()
        self.unit.stdout_thread = MagicMock()
        self.unit.stderr_thread = MagicMock()

        self.unit.cleanup()

        # 验证线程被回收且文件被关闭
        self.unit.stdout_thread.join.assert_called_once()
        self.unit.stderr_thread.join.assert_called_once()
        self.unit.stdout_handle.close.assert_called_once()
        self.unit.stderr_handle.close.assert_called_once()
        self.unit.stats_handle.close.assert_called_once()

    @patch("builtins.open", new_callable=mock_open)
    def test_prepare_execution_context_env_merge(self, mock_file):
        # 1. 准备 Mock 数据
        mock_sim_info = MagicMock()
        mock_sim_info.binary = "/usr/bin/python3"
        mock_sim_info.binary_args = ["--version", "-v"]
        # 模拟自定义环境变量
        mock_sim_info.env = {"MY_CUSTOM_VAR": "hello", "PATH": "custom_path"}

        # 2. 实例化对象 (路径参数在这里不重要，用 Mock 占位)
        # 注意：必须提供 stats_path 参数
        stdout_mock = MagicMock(spec=Path)
        stderr_mock = MagicMock(spec=Path)
        stats_mock = MagicMock(spec=Path)
        unit = LocalSimUnit(mock_sim_info, stdout_mock, stderr_mock, stats_mock)

        # 3. 执行测试方法
        exec_cmd, env = unit._prepare_execution_context()

        # 4. 断言验证
        # 验证命令组合是否正确
        self.assertEqual(exec_cmd, ["/usr/bin/python3", "--version", "-v"])

        # 验证环境变量包含系统变量
        self.assertIn("PATH", env)
        # 验证环境变量包含自定义变量，且自定义变量具有更高优先级（覆盖了系统的 PATH）
        self.assertEqual(env["MY_CUSTOM_VAR"], "hello")
        self.assertEqual(env["PATH"], "custom_path")

        # 验证原始系统变量（如 HOME 或 USER）依然存在
        if "HOME" in os.environ:
            self.assertEqual(env["HOME"], os.environ["HOME"])
