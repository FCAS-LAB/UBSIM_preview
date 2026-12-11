#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.

import json
from pathlib import Path
from typing import Dict

from src.core.utils.logger import get_logger

logger = get_logger("config_loader")


class ConfigFileLoader:
    """
    配置文件加载器类
    
    该类用于从指定路径加载JSON配置文件，并提供统一的错误处理。
    """

    def __init__(self, config_path: str):
        """
        初始化配置文件加载器
        
        :param config_path: 配置文件路径
        """
        self.config_path = config_path

    def load(self) -> Dict:
        """
        加载并解析JSON配置文件
        
        该方法从指定路径读取JSON格式的配置文件，并返回解析后的字典结构。
        如果文件不存在或JSON格式错误，将抛出相应的异常。
        
        :return: 包含配置信息的字典
        :raises FileNotFoundError: 当配置文件不存在时抛出
        :raises json.JSONDecodeError: 当配置文件格式错误时抛出
        """
        path = Path(self.config_path)
        
        if not path.exists():
            raise FileNotFoundError(f"Configuration file not found: {self.config_path}")
        
        try:
            with open(path, "r", encoding="utf-8") as f:
                config = json.load(f)
            
            logger.info(f"Successfully loaded configuration from: {self.config_path}")
            return config
            
        except json.JSONDecodeError as e:
            raise json.JSONDecodeError(
                f"Failed to parse JSON configuration file: {self.config_path}",
                e.doc,
                e.pos
            ) from e
