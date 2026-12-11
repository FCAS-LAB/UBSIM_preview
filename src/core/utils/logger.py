#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
日志配置模块
该模块用于初始化和配置应用程序的日志记录系统，支持控制台和文件输出
"""

import logging
import logging.config

from src.core.utils.constant import constant


def setup_logging(log_to_file: bool = True, keep_original: bool = False):
    """
    :param log_to_file: 是否保存到日志文件
    :param keep_original: 日志不添加任何格式
    配置logging系统，支持基于模块名的分层管理
    """
    log_filename = None
    if log_to_file:
        # 保持 constant.CUR_LOG_DIR 的引用
        constant.CUR_LOG_DIR.mkdir(exist_ok=True, parents=True)
        log_filename = constant.CUR_LOG_DIR / "ubsim_manager.log"

    # 如果 keep_original 为 True，选择只有 %(message)s 的格式器
    active_formatter = "raw" if keep_original else "standard"

    # 构建handlers配置
    handlers = {
        "console": {
            "class": "logging.StreamHandler",
            "level": constant.CONSOLE_LOG_LEVEL,
            "formatter": active_formatter,       # 动态应用格式
            "stream": "ext://sys.stdout"
        }
    }

    # 如果需要输出到文件，添加file handler
    if log_to_file and log_filename:
        handlers["file"] = {
            "class": "logging.FileHandler",
            "level": constant.FILE_LOG_LEVEL,
            "filename": str(log_filename),
            "formatter": active_formatter,       # 动态应用格式
            "encoding": "utf8"
        }

    # 构建完整的配置
    config = {
        "version": 1,
        "disable_existing_loggers": False,
        "formatters": {
            "standard": {
                "format": "%(asctime)s [%(levelname)s] %(name)s - %(message)s",
                "datefmt": "%Y-%m-%d %H:%M:%S"
            },
            "raw": {      # 新增：无前缀格式定义
                "format": "%(message)s"
            }
        },
        "handlers": handlers,
        "loggers": {
            "": {
                "level": constant.LOG_LEVEL,
                "handlers": list(handlers.keys())
            }
        }
    }

    logging.config.dictConfig(config)


def get_logger(module_name: str) -> logging.Logger:
    """
    获取或创建指定模块的logger

    :param module_name: 模块名称（如 "sim_manager", "config_compiler"）
    :return: 该模块的logger实例
    """
    logger = logging.getLogger(module_name)
    return logger


class DynamicAdapter(logging.LoggerAdapter):
    """
    动态适配器，用于为日志消息添加前缀。
    保留此类以支持需要为每个仿真器实例添加前缀的场景（如 sim_unit）。
    """
    def process(self, msg, kwargs):
        """处理日志消息，添加前缀。"""
        prefix = self.extra.get('prefix', '')
        return f"{prefix} {msg}", kwargs