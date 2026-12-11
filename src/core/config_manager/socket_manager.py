#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
import os
import shutil
import uuid
from pathlib import Path
from typing import Dict, Tuple, Optional

from src.core.utils.constant import constant
from src.core.utils.logger import get_logger

logger = get_logger("socket_manager")


class SocketManager:
    """
    Socket目录管理器，负责socket临时目录的生命周期管理
    
    职责：
    1. 验证 socket目录路径
    2. 创建唯一的socket子目录
    3. 清理socket目录
    """

    def __init__(self, base_socket_dir: str = None):
        """
        初始化socket管理器

        :param base_socket_dir: socket基目录路径，默认使用常量
        """
        self.base_socket_dir = base_socket_dir or str(constant.DEFAULT_SOCKET_DIR)
        self.current_socket_dir = ""

    def _user_socket_dir(self) -> str:
        uid = getattr(os, "getuid", lambda: os.environ.get("USER", "user"))()
        return str(Path(constant.ROOT_TMP_DIR) / f"ubsim-socket-{uid}")

    def _candidate_base_dirs(self, requested_base_dir: str):
        candidates = [
            requested_base_dir,
            os.environ.get("UBSIM_SOCKET_DIR"),
            self._user_socket_dir(),
        ]
        seen = set()
        for candidate in candidates:
            if not candidate or candidate in seen:
                continue
            seen.add(candidate)
            yield candidate

    def validate_socket_dir(self, base_dir: str) -> None:
        """
        验证socket目录路径的合法性

        :param base_dir: socket基目录路径
        :raises: NotADirectoryError: 路径存在但不是目录
        :raises: PermissionError: 权限不足
        """
        path = Path(base_dir)

        if not path.exists():
            return

        if not path.is_dir():
            raise NotADirectoryError(f"Path exists but is not a directory: {base_dir}")

        if not os.access(path, os.W_OK | os.X_OK):
            raise PermissionError(f"Insufficient permissions for directory: {base_dir}")

    def create_socket_subdir(self, base_dir: Optional[str] = None) -> str:
        """
        创建唯一的socket子目录

        :param base_dir: 可选的基目录路径，如果提供则覆盖当前base_socket_dir
        :return: 创建的子目录完整路径
        :raises: OSError: 目录创建或验证失败
        """
        requested_base_dir = base_dir if base_dir else self.base_socket_dir
        effective_base_dir = None
        errors = []
        for candidate in self._candidate_base_dirs(requested_base_dir):
            try:
                self.validate_socket_dir(candidate)
                os.makedirs(candidate, exist_ok=True)
                self.validate_socket_dir(candidate)
                effective_base_dir = candidate
                if candidate != requested_base_dir:
                    logger.warning(f"{requested_base_dir} is invalid, using {candidate}")
                break
            except Exception as e:
                errors.append(f"{candidate}: {e}")

        if effective_base_dir is None:
            raise OSError("No usable socket directory found: " + "; ".join(errors))

        unique_id = str(uuid.uuid4())[:8]
        sub_dir_name = f"sock_{unique_id}"
        sub_dir_path = Path(effective_base_dir) / sub_dir_name

        os.makedirs(sub_dir_path, exist_ok=True)
        self.current_socket_dir = str(sub_dir_path)
        
        logger.info(f"Created socket directory: {self.current_socket_dir}")
        return self.current_socket_dir

    def cleanup(self) -> None:
        """
        清理socket临时目录

        :return: None
        :raises: RuntimeError: 清理失败时抛出
        """
        if not self.current_socket_dir:
            logger.warning("No socket directory to clean up")
            return

        try:
            if os.path.exists(self.current_socket_dir):
                shutil.rmtree(self.current_socket_dir)
                logger.info(f"Cleaned up socket directory: {self.current_socket_dir}")
        except Exception as e:
            raise RuntimeError(f"Failed to cleanup socket directory at {self.current_socket_dir}") from e

    def get_socket_dir(self) -> str:
        """
        获取当前socket目录路径

        :return: socket目录路径
        """
        if not self.current_socket_dir:
            self.current_socket_dir = self.create_socket_subdir()
        return self.current_socket_dir
