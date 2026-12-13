#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
import unittest
import os
import logging
from pathlib import Path

from src.core.utils.constant import constant
from src.core.utils.logger import setup_logging
from tests import REAL_LOGGER_FILE_HANDLER_INIT, dummy_logger_file_handler_init


class TestLogger(unittest.TestCase):
    """
    Logger测试类
    """
    def setUp(self):
        """
        测试类初始化方法
        """
        # 记录Log输出目录中已有的文件
        if not os.path.exists(constant.CUR_LOG_DIR):
            self.initial_files = set()
        else:
            self.initial_files = set(os.listdir(constant.CUR_LOG_DIR))

        # 解除Logger对FileHandler的屏蔽
        logging.FileHandler.__init__ = REAL_LOGGER_FILE_HANDLER_INIT

    def tearDown(self):
        """
        测试类结束清理方法
        """
        # 获取所有 logger 并关闭它们的 handlers
        for handler in logging.root.handlers[:]:
            handler.close()
            logging.root.removeHandler(handler)

        # 找出因测试在Log输出目录中新增的文件
        current_files = set(os.listdir(constant.CUR_LOG_DIR)) if os.path.exists(constant.CUR_LOG_DIR) else set()
        new_files = current_files - self.initial_files
        # 强制删除新增的文件
        for file in new_files:
            file_path = Path(constant.CUR_LOG_DIR) / file
            if file_path.is_file():
                os.remove(file_path)

        # 恢复Logger对FileHandler的屏蔽
        logging.FileHandler.__init__ = dummy_logger_file_handler_init

    def test_logger_first_initialize(self):
        """
        测试Logger首次初始化方法
        """
        # 初始化Logger
        setup_logging()

        # 找出因Logger初始化在Log输出目录中新增的文件
        current_files = set(os.listdir(constant.CUR_LOG_DIR)) if os.path.exists(constant.CUR_LOG_DIR) else set()
        new_files = current_files - self.initial_files
        # 此处应只生成一个Log文件
        self.assertEqual(len(new_files), 1)

        # 判断Log文件名是否符合预期
        log_file = new_files.pop()
        expected_name = "ubsim_manager.log"
        self.assertEqual(expected_name, log_file)
