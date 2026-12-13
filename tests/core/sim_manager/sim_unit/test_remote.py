#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
"""
import unittest
from pathlib import Path
from unittest.mock import MagicMock, patch, call

from src.core.sim_manager.sim_unit.remote import RemoteSimUnit, SSHExecutor


class TestRemoteSimUnit(unittest.TestCase):
    def setUp(self):
        # 模拟 sim_info 配置对象
        self.sim_info = MagicMock()
        self.sim_info.ip = "127.0.0.1"
        self.sim_info.username = "test_user"
        self.sim_info.password = "password123"
        self.sim_info.binary = "/path/to/bin"
        self.sim_info.binary_args = ["--arg1", "val1"]
        self.sim_info.env = "dev"
        self.sim_info.log_to_console = True

        self.stdout_path = Path("/tmp/stdout.log")
        self.stderr_path = Path("/tmp/stderr.log")
        self.stats_path = Path("/tmp/stats.log")

        # Mock SSHExecutor 防止真实的网络连接
        with patch('src.core.sim_manager.sim_unit.remote.SSHExecutor') as mock_executor:
            mock_val = MagicMock()
            mock_val.host = self.sim_info.ip
            mock_executor.return_value = mock_val
            self.unit = RemoteSimUnit(self.sim_info, self.stdout_path, self.stderr_path, self.stats_path)
            self.mock_executor = self.unit.executor

    def test_init(self):
        """测试初始化是否正确配置了 Executor"""
        self.assertEqual(self.unit.executor.host, "127.0.0.1")
        self.assertEqual(self.unit.pid, None)

    @patch('src.core.sim_manager.sim_unit.remote.threading.Thread')
    def test_start_success(self, mock_thread):
        """测试启动流程：上传、运行、启动日志线程"""
        self.mock_executor.path_exists.return_value = False
        self.mock_executor.run_background.return_value = 12345  # 模拟返回 PID

        self.unit.start()

        # 验证文件是否上传
        self.mock_executor.upload_file.assert_called_with(self.sim_info.binary, self.sim_info.binary)
        # 验证命令是否执行
        self.mock_executor.run_background.assert_called_once()
        self.assertEqual(self.unit.pid, 12345)
        # 验证日志镜像线程是否启动 (stdout + stderr)
        self.assertEqual(mock_thread.call_count, 2)

    def test_is_alive(self):
        """测试存活检查逻辑"""
        self.unit.pid = 12345
        self.mock_executor.check_alive.return_value = True
        self.assertTrue(self.unit.is_alive())

        self.mock_executor.check_alive.assert_called_with(12345)

    def test_terminate(self):
        """测试停止信号发送"""
        self.unit.pid = 12345
        self.unit.terminate()
        self.mock_executor.send_kill_signal.assert_called_with(12345, force=False)

    def test_cleanup(self):
        """测试清理流程：同步日志并关闭连接"""
        self.unit.pid = 12345
        # 模拟线程对象
        self.unit.stdout_thread = MagicMock()
        self.unit.stderr_thread = MagicMock()

        self.unit.cleanup()

        # 验证日志是否下载
        sync_calls = [
            call(str(self.stdout_path), str(self.stdout_path)),
            call(str(self.stderr_path), str(self.stderr_path))
        ]
        self.mock_executor.download_file.assert_has_calls(sync_calls)

    def test_tail_to_local_logic(self):
        """测试日志拉取逻辑（内部方法测试）"""
        mock_stdout = MagicMock()
        # 模拟 readline 产生一行数据后结束
        mock_stdout.readline.side_effect = ["log line 1\n", ""]
        self.mock_executor.client.exec_command.return_value = (MagicMock(), mock_stdout, MagicMock())

        local_stream = MagicMock()
        self.unit._tail_to_local(Path("/remote/path"), local_stream)

        # 验证是否写入了本地流
        local_stream.write.assert_called_with("log line 1\n")
        local_stream.flush.assert_called()


class TestSSHExecutor(unittest.TestCase):
    def test_run_background_cmd_format(self):
        # 1. 初始化对象
        executor = SSHExecutor("1.1.1.1", "root")

        # 模拟 _execute_and_check，第一次是 mkdir，第二次返回模拟 PID
        executor._execute_and_check = MagicMock(side_effect=["", "12345"])

        # 2. 准备参数
        cmd_list = ["./sim_tool", "--mode", "fast"]
        env = {"G_VAR": "v1", "PATH": "/usr/bin"}
        stdout = Path("/tmp/logs/out.log")
        stderr = Path("/tmp/logs/err.log")
        stats_path = Path("/tmp/logs/stats.log")

        # 3. 执行被测方法 - 传入 stats_path 参数
        pid = executor.run_background(cmd_list, env, stdout, stderr, stats_path)

        # 4. 验证结果
        self.assertEqual(pid, 12345)

        # 重点：验证第二次调用的 exec_cmd 字符串是否拼装正确
        # 获取第二次调用的参数
        actual_exec_cmd = executor._execute_and_check.call_args_list[1][0][0]

        # 验证环境变量
        self.assertIn("export G_VAR=v1 PATH=/usr/bin", actual_exec_cmd)
        # 验证命令与重定向 (注意 shlex.quote 会给路径加单引号)
        self.assertIn("./sim_tool --mode fast", actual_exec_cmd)
        # 验证 awk 过滤逻辑中的输出重定向（检查关键部分是否存在）
        self.assertIn("print >", actual_exec_cmd)
        # 验证 stderr 重定向
        self.assertIn("2>", actual_exec_cmd)
        # 验证后台运行与 PID 获取
        self.assertTrue(actual_exec_cmd.endswith("& echo $!)"))
        # 验证所有路径都存在于命令中（检查关键路径）
        self.assertIn("out.log", actual_exec_cmd)
        self.assertIn("err.log", actual_exec_cmd)
        self.assertIn("stats.log", actual_exec_cmd)
