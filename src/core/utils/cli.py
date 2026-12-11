#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.


def welcome_message():
    """打印欢迎 Banner"""
    print(r"""
  _   _  ____      ____ ___ __  __ 
 | | | || __ )    / ___|_ _|  \/  |
 | | | ||  _ \____\___ \| || |\/| |
 | |_| || |_) |_____|_) | || |  | |
  \___/ |____/     |____/___|_|  |_|
    """)


def get_user_input_path(default_path: str) -> str:
    """
    交互式获取用户输入的配置文件路径。

    :param default_path: 默认的配置文件路径
    :return: 用户确认的文件路径
    """
    print(f"Please specify the topology configuration file.")
    user_input = input(f"Path [{default_path}]: ").strip()

    if not user_input:
        return default_path
    return user_input