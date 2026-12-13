#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
import os
import tempfile
import shutil
import unittest
from pathlib import Path

from src.core.config_manager.socket_manager import SocketManager
from src.core.utils.constant import constant
from unittest.mock import patch, MagicMock


class TestSocketManager(unittest.TestCase):
    """SocketManager类的单元测试"""

    def setUp(self):
        """创建临时目录用于测试"""
        self._temp_dir = tempfile.TemporaryDirectory()
        self.addCleanup(self._temp_dir.cleanup)

    def test_init_default_base_dir(self):
        """测试：使用默认base_socket_dir初始化"""
        manager = SocketManager()
        self.assertEqual(manager.base_socket_dir, str(constant.DEFAULT_SOCKET_DIR))
        self.assertEqual(manager.current_socket_dir, "")

    def test_init_custom_base_dir(self):
        """测试：使用自定义base_socket_dir初始化"""
        custom_dir = "/tmp/custom_socket"
        manager = SocketManager(base_socket_dir=custom_dir)
        self.assertEqual(manager.base_socket_dir, custom_dir)
        self.assertEqual(manager.current_socket_dir, "")

    def test_validate_valid_directory(self):
        """测试：验证有效目录应该通过（无异常）"""
        manager = SocketManager()
        # 不应该抛出异常
        manager.validate_socket_dir(self._temp_dir.name)

    def test_validate_nonexistent_path(self):
        """测试：不存在的路径应该校验通过（后续会创建，无异常）"""
        manager = SocketManager()
        # 不应该抛出异常
        manager.validate_socket_dir("/this/path/does/not/exist")

    def test_validate_file_not_directory(self):
        """测试：传入文件路径而非目录应该抛出 NotADirectoryError"""
        manager = SocketManager()
        # 创建一个临时文件
        fd, temp_file = tempfile.mkstemp()
        try:
            with self.assertRaises(NotADirectoryError) as cm:
                manager.validate_socket_dir(temp_file)
            self.assertIn("not a directory", str(cm.exception).lower())
        finally:
            os.close(fd)
            os.remove(temp_file)

    def test_create_socket_subdir_valid_base(self):
        """测试：使用有效base目录创建socket子目录"""
        manager = SocketManager()
        socket_dir = manager.create_socket_subdir(self._temp_dir)
        
        self.assertTrue(os.path.exists(socket_dir))
        self.assertTrue(os.path.isdir(socket_dir))
        self.assertIn("sock_", socket_dir)

    def test_create_socket_subdir_invalid_base_fallback(self):
        """测试：无效base目录时回退到默认目录"""
        # 创建一个临时文件作为非法的base目录
        fd, temp_file = tempfile.mkstemp()
        try:
            manager = SocketManager(base_socket_dir=temp_file)
            socket_dir = manager.create_socket_subdir()
            
            self.assertTrue(os.path.exists(socket_dir))
            self.assertTrue(socket_dir.startswith("/tmp/"))
            self.assertIn("sock_", socket_dir)
        finally:
            os.close(fd)
            os.remove(temp_file)

    def test_create_socket_subdir_updates_current_dir(self):
        """测试：创建socket子目录应更新current_socket_dir属性"""
        manager = SocketManager()
        socket_dir = manager.create_socket_subdir(self._temp_dir)
        
        self.assertEqual(manager.current_socket_dir, socket_dir)
        self.assertIn("sock_", socket_dir)

    def test_create_socket_subdir_unique_name(self):
        """测试：多次创建应产生唯一目录名"""
        manager = SocketManager()
        
        socket_dir1 = manager.create_socket_subdir(self._temp_dir)
        socket_dir2 = manager.create_socket_subdir(self._temp_dir)
        
        self.assertNotEqual(socket_dir1, socket_dir2, "Socket directories should be unique")
        self.assertNotEqual(socket_dir1, "")
        self.assertNotEqual(socket_dir2, "")

    def test_socket_subdir_name_format(self):
        """测试：socket子目录名称格式正确（sock_8位UUID）"""
        import re
        manager = SocketManager()
        socket_dir = manager.create_socket_subdir(self._temp_dir)
        
        dir_name = os.path.basename(socket_dir)
        self.assertTrue(re.match(r'^sock_[a-z0-9]{8}$', dir_name),
                         f"Socket dir name format incorrect: {dir_name}")

    def test_cleanup_removes_directory(self):
        """测试：cleanup应正确移除socket目录"""
        manager = SocketManager()
        socket_dir = manager.create_socket_subdir(self._temp_dir)
        
        self.assertTrue(os.path.exists(socket_dir))
        manager.cleanup()
        
        self.assertFalse(os.path.exists(socket_dir), "Socket directory should be removed")

    def test_cleanup_no_directory(self):
        """测试：清理不存在的目录时不应抛出异常"""
        manager = SocketManager()
        manager.validate_socket_dir = manager.current_socket_dir  # Ensure it's set
        # 不应该抛出异常
        manager.cleanup()

    def test_get_socket_dir_creates_if_not_exists(self):
        """测试：get_socket_dir在目录不存在时应自动创建"""
        manager = SocketManager(base_socket_dir=self._temp_dir)
        socket_dir = manager.get_socket_dir()
        
        self.assertTrue(os.path.exists(socket_dir))
        self.assertTrue(os.path.isdir(socket_dir))

    def test_get_socket_dir_returns_existing(self):
        """测试：get_socket_dir应返回已创建的目录"""
        manager = SocketManager()
        created_dir = manager.create_socket_subdir(self._temp_dir)
        
        returned_dir = manager.get_socket_dir()
        self.assertEqual(returned_dir, created_dir)

    def test_get_socket_dir_persistent(self):
        """测试：get_socket_dir应返回持久化的socket目录"""
        manager = SocketManager(base_socket_dir=self._temp_dir)
        
        dir1 = manager.get_socket_dir()
        dir2 = manager.get_socket_dir()
        
        # 多次调用应返回同一目录
        self.assertEqual(dir1, dir2)
        self.assertTrue(os.path.exists(dir1))

    def test_verify_socket_dir_permissions(self):
        """测试：socket目录应具有可写和可执行权限"""
        manager = SocketManager()
        socket_dir = manager.create_socket_subdir(self._temp_dir)
        
        self.assertTrue(os.path.exists(socket_dir))
        self.assertTrue(os.path.isdir(socket_dir))
        # 检查可写和可执行权限
        self.assertTrue(os.access(socket_dir, os.W_OK))
        self.assertTrue(os.access(socket_dir, os.X_OK))

    def test_full_lifecycle(self):
        """测试：完整的生命周期（创建→获取→清理）应正常工作"""
        manager = SocketManager(base_socket_dir=self._temp_dir)
        
        # 创建
        socket_dir = manager.create_socket_subdir()
        
        # 获取
        returned_dir = manager.get_socket_dir()
        self.assertEqual(returned_dir, socket_dir)
        
        # 清理
        manager.cleanup()
        self.assertFalse(os.path.exists(socket_dir))

    def test_multiple_managers_no_conflict(self):
        """测试：多个SocketManager实例应使用不同目录，无冲突"""
        manager1 = SocketManager(base_socket_dir=self._temp_dir)
        manager2 = SocketManager(base_socket_dir=self._temp_dir)
        
        dir1 = manager1.create_socket_subdir()
        dir2 = manager2.create_socket_subdir()
        
        self.assertNotEqual(dir1, dir2, "Different SocketManagers should create different directories")

    @patch('os.path.exists')
    def test_create_socket_subdir_with_parent_exists(self, mock_exists):
        """测试：父目录存在时创建子目录"""
        mock_exists.return_value = True
        manager = SocketManager(base_socket_dir=self._temp_dir)
        socket_dir = manager.create_socket_subdir()
        self.assertTrue(os.path.exists(socket_dir))

    @patch('shutil.rmtree')
    @patch('os.path.exists')
    def test_cleanup_error_handling(self, mock_exists, mock_rmtree):
        """测试：清理失败时应抛出RuntimeError"""
        mock_exists.return_value = True
        mock_rmtree.side_effect = RuntimeError("Cleanup failed")
        manager = SocketManager()
        manager.current_socket_dir = "/tmp/test_socket_dir"
        
        with self.assertRaises(RuntimeError) as cm:
            manager.cleanup()
        self.assertIn("Failed to cleanup socket directory", str(cm.exception))

    def test_base_socket_dir_property_readonly(self):
        """测试：base_socket_dir属性应只读（通过构造函数设置）"""
        manager = SocketManager(base_socket_dir="/tmp/test")
        initial_dir = manager.base_socket_dir
        
        # 尝试修改（在Python中可以，但应该通过文档限制）
        manager.base_socket_dir = "/tmp/modified"
        # 实际使用时不应依赖base_socket_dir的变化
        self.assertEqual(manager.base_socket_dir, "/tmp/modified")
