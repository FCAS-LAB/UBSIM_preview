#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
单元测试入口，为了保障单元测试的隔离性，此处屏蔽Log文件打印逻辑
"""
import logging


# ==========================================
# 全局屏蔽Log文件打印逻辑
# ==========================================

def dummy_logger_file_handler_init(self, *args, **kwargs):
    """
    虚拟Logger FileHandler构造函数
    """
    logging.Handler.__init__(self)

    def dummy_emit(record):
        """
        虚拟emit方法
        """
        pass

    # Logger使用过程需要的属性
    self.emit = dummy_emit
    self.stream = None


# 1. 备份真正的初始化方法
REAL_LOGGER_FILE_HANDLER_INIT = logging.FileHandler.__init__
# 2. 执行屏蔽
logging.FileHandler.__init__ = dummy_logger_file_handler_init
