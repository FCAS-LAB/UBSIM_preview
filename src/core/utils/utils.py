#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
公共工具方法集合
"""

import importlib
import inspect
import json
import pkgutil
import re
from datetime import datetime
from decimal import Decimal
from pathlib import Path


def get_datetime():
    """
    返回当前UTC时间，为方便后续因时区问题的修改，此处提取工具函数。
    :return: 当前UTC时间的datetime对象
    """
    return datetime.utcnow()


def read_json(file_path, encoding="utf-8"):
    """
    读取json文件
    :param file_path: 文件路径
    :param encoding: 编码方式，默认 utf-8.
    :return:
    """

    with open(file_path, "r", encoding=encoding) as f:
        return json.load(f)


def load_all_subclasses(base_cls):
    # 1. 自动定位基类的包路径和包名
    mod = inspect.getmodule(base_cls)
    pkg_path = [str(Path(mod.__file__).parent)]
    pkg_name = mod.__package__ + "." if mod.__package__ else ""

    # 2. 递归扫描并导入（walk_packages 负责递归）
    for info in pkgutil.walk_packages(pkg_path, prefix=pkg_name):
        importlib.import_module(info.name)

    # 3. 返回所有子类（递归获取孙子类等）
    def get_subs(cls):
        return set(cls.__subclasses__()).union([s for c in cls.__subclasses__() for s in get_subs(c)])

    return list(get_subs(base_cls))


def convert_time(source_time: str, target_time_unit: str) -> Decimal:
    units = {
        "d": Decimal("86400"), "h": Decimal("3600"), "m": Decimal("60"),
        "s": Decimal("1"), "ms": Decimal("0.001"), "us": Decimal("0.000001"),
        "ns": Decimal("1e-9"), "ps": Decimal("1e-12"), "fs": Decimal("1e-15"),
    }

    # 1. 预处理：转小写并去除首尾空格
    s_raw = source_time.strip().lower()
    t_unit = target_time_unit.strip().lower()

    # 2. 正则匹配：分离数字部分和末尾的单位部分
    # ([+\-]?[\d\.e]+) 匹配数值，([a-z]*) 匹配末尾字母单位
    match = re.match(r"^([+\-]?[\d\.e]+)\s*([a-z]*)$", s_raw)
    if not match:
        raise ValueError(f"Illegal format: {source_time}")

    val_str, s_unit = match.groups()

    # 若无单位，默认是秒
    if not s_unit:
        s_unit = "s"

    # 校验单位是否在字典中
    if s_unit not in units or t_unit not in units:
        raise ValueError(f"Not supported unit: {s_unit} or {t_unit}")

    # 转换数值（Decimal 会校验 val_str 是否为合法数字）
    try:
        val = Decimal(val_str)
    except Exception as e:
        raise ValueError(f"Invalid value: {val_str}") from e

    return (val * units[s_unit]) / units[t_unit]
