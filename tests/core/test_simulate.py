# !/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
import unittest
from unittest.mock import patch, MagicMock
from src.core.workflows.simulate import compile_config, run_simulate, cleanup_socket_dir
from src.core.utils.constant import constant


class TestSimulate(unittest.TestCase):

    @patch('src.core.workflows.simulate.os.path.exists')
    @patch('src.core.workflows.simulate.ConfigCompiler')
    def test_compile_config_success(self, mock_compiler_cls, mock_exists):
        """测试配置编译流程"""
        # 模拟文件存在
        mock_exists.return_value = True
        
        # 模拟编译器返回一个实例
        mock_compiler_instance = mock_compiler_cls.return_value

        result = compile_config("fake_path.json")

        # 断言
        mock_exists.assert_called_once_with("fake_path.json")
        mock_compiler_cls.assert_called_once_with("fake_path.json")
        mock_compiler_instance.compile.assert_called_once()
        self.assertEqual(result, mock_compiler_instance)

    @patch('src.core.workflows.simulate.os.path.exists')
    def test_compile_config_file_not_found(self, mock_exists):
        """测试文件不存在时抛出异常"""
        mock_exists.return_value = False
        with self.assertRaises(FileNotFoundError):
            compile_config("invalid_path.json")

    @patch('src.core.workflows.simulate.cleanup_socket_dir')
    @patch('src.core.workflows.simulate.compile_config')
    @patch('src.core.workflows.simulate.SimManager')
    def test_run_simulate_workflow(self, mock_manager_cls, mock_compile_config, mock_cleanup):
        """
        测试 run_simulate 的完整生命周期：
        编译 -> 创建目录 -> 初始化 Manager -> 启动 -> 等待 -> 停止 -> 清理 -> 清理 socket 目录
        """
        # 1. 准备 Mock 数据
        mock_compiler_instance = MagicMock()
        mock_compiler_instance.output_data = "mock_config_data"
        mock_compiler_instance.socket_dir = "/tmp/mock_socket_dir"
        mock_compile_config.return_value = mock_compiler_instance


        mock_manager_instance = mock_manager_cls.return_value

        # 2. 执行被测函数
        run_simulate("test_config.json")

        # 3. 验证调用链路
        mock_compile_config.assert_called_once_with("test_config.json")

        # 验证 Manager 的实例化使用的是 compiler 的 output_data
        mock_manager_cls.assert_called_once_with("mock_config_data", constant.CUR_LOG_DIR)

        # 验证方法执行顺序
        mock_manager_instance.start_all_sims.assert_called_once()
        mock_manager_instance.wait_until_all_masters_finished.assert_called_once()
        mock_manager_instance.stop_all_sims.assert_called_once()
        mock_manager_instance.cleanup.assert_called_once()

        # 验证清理 socket 目录被正确调用
        mock_cleanup.assert_called_once_with("/tmp/mock_socket_dir")

    @patch('src.core.workflows.simulate.cleanup_socket_dir')
    @patch('src.core.workflows.simulate.compile_config')
    @patch('src.core.workflows.simulate.SimManager')
    def test_run_simulate_gm_gw_workflow(self, mock_manager_cls, mock_compile_config, mock_cleanup):
        """测试 gm_gw.enabled=true 时走按需同步运行路径。"""
        mock_compiler_instance = MagicMock()
        mock_compiler_instance.output_data = MagicMock()
        mock_compiler_instance.output_data.gm_gw = {"enabled": True}
        mock_compiler_instance.socket_dir = "/tmp/mock_socket_dir"
        mock_compile_config.return_value = mock_compiler_instance
        mock_manager_instance = mock_manager_cls.return_value

        run_simulate("test_config.json")

        mock_manager_instance.run_gm_gw_controlled.assert_called_once()
        mock_manager_instance.start_all_sims.assert_not_called()
        mock_manager_instance.wait_until_all_masters_finished.assert_not_called()
        mock_manager_instance.stop_all_sims.assert_called_once()
        mock_manager_instance.cleanup.assert_called_once()
        mock_cleanup.assert_called_once_with("/tmp/mock_socket_dir")

    @patch('src.core.workflows.simulate.compile_config')
    @patch('src.core.workflows.simulate.SimManager')
    def test_run_simulate_exception_handling(self, mock_manager_cls, mock_compile_config):
        """测试即便运行中报错，也会执行 manager 的清理动作"""
        # 模拟 start_all_sims 抛出异常
        mock_manager_instance = mock_manager_cls.return_value
        mock_manager_instance.start_all_sims.side_effect = Exception("Sim Error")

        # 模拟 compiler 以防报错前置
        mock_compiler_instance = MagicMock()
        mock_compile_config.return_value = mock_compiler_instance

        # 执行并捕获异常
        with self.assertRaises(Exception):
            run_simulate("test_config.json")

        # 关键断言：finally 块中的动作必须被执行
        mock_manager_instance.stop_all_sims.assert_called_once()
        mock_manager_instance.cleanup.assert_called_once()
    
    @patch('src.core.workflows.simulate.shutil.rmtree')
    @patch('src.core.workflows.simulate.os.path.exists')
    def test_cleanup_socket_dir_success(self, mock_exists, mock_rmtree):
        """测试 socket 目录存在时，能成功清理"""
        mock_exists.return_value = True
        cleanup_socket_dir("/tmp/fake_socket")
        mock_rmtree.assert_called_once_with("/tmp/fake_socket")

    @patch('src.core.workflows.simulate.shutil.rmtree')
    @patch('src.core.workflows.simulate.os.path.exists')
    def test_cleanup_socket_dir_not_exists(self, mock_exists, mock_rmtree):
        """测试 socket 目录不存在时，不会调用 rmtree"""
        mock_exists.return_value = False
        cleanup_socket_dir("/tmp/fake_socket")
        mock_rmtree.assert_not_called()

    @patch('src.core.workflows.simulate.logger.warning')
    @patch('src.core.workflows.simulate.shutil.rmtree')
    @patch('src.core.workflows.simulate.os.path.exists')
    def test_cleanup_socket_dir_exception(self, mock_exists, mock_rmtree, mock_logger_warning):
        """测试清理时如果 shutil.rmtree 抛出异常，能够被正确捕获不中断程序"""
        mock_exists.return_value = True
        mock_rmtree.side_effect = PermissionError("Permission Denied")
        
        # 调用时不会抛出异常，因为被 except 捕获了
        cleanup_socket_dir("/tmp/fake_socket")
        
        mock_logger_warning.assert_called_once()
        self.assertIn("Failed to cleanup socket directory", mock_logger_warning.call_args[0][0])
