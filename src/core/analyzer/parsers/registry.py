#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
ParserRegistry 模块 - Parser 注册中心

提供组件解析器的注册和获取功能，支持按组件名称获取对应的 Parser 实例。

Parser 初始化只需传入 stats_file，自动从日志中提取路径 A/B。
"""

from typing import Dict, Optional, Type

from src.core.analyzer.parsers.base_parser import BaseParser
from src.core.analyzer.parsers.ns3ub_parser import Ns3ubParser
from src.core.analyzer.parsers.gem5_parser import Gem5Parser
from src.core.analyzer.parsers.ramulator_parser import RamulatorParser
from src.core.utils.logger import get_logger

logger = get_logger("parser_registry")


class ParserRegistry:
    """
    Parser 注册中心。

    管理所有组件解析器的注册和获取。
    """

    # 全局注册表
    _parsers: Dict[str, Type[BaseParser]] = {}

    @classmethod
    def register(cls, component_name: str, parser_class: Type[BaseParser]):
        """
        注册组件解析器。

        :param component_name: 组件名称（小写）
        :param parser_class: Parser 类
        """
        cls._parsers[component_name.lower()] = parser_class
        logger.info(f"Registered parser: {component_name} -> {parser_class.__name__}")

    @classmethod
    def get(cls, component_name: str) -> Optional[Type[BaseParser]]:
        """
        获取组件解析器类。

        :param component_name: 组件名称
        :return: Parser 类，如果未注册返回 None
        """
        return cls._parsers.get(component_name.lower())

    @classmethod
    def create(cls, component_name: str, stats_file: str = None, sim_id: str = None) -> Optional[BaseParser]:
        """
        创建组件解析器实例。

        Parser 从 stats_file 自动提取路径 A（实时指标）和路径 B（最终指标）。

        :param component_name: 组件名称
        :param stats_file: 主日志文件路径（如 gem5.stats.log）
        :param sim_id: 组件实例名称（如 gem5-0, gem5-1）
        :return: Parser 实例，如果未注册返回 None
        """
        parser_class = cls.get(component_name)
        if parser_class is None:
            logger.warning(f"Parser not found for component: {component_name}")
            return None

        try:
            return parser_class(stats_file=stats_file, sim_id=sim_id)
        except Exception as e:
            logger.error(f"Failed to create parser for {component_name}: {e}")
            return None

    @classmethod
    def list_components(cls) -> list:
        """
        列出所有已注册的组件名称。

        :return: 组件名称列表
        """
        return list(cls._parsers.keys())


# 自动注册内置组件解析器
ParserRegistry.register("ns3ub", Ns3ubParser)
ParserRegistry.register("gem5", Gem5Parser)
ParserRegistry.register("ramulator", RamulatorParser)
