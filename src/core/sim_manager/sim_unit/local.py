#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
本地执行模块
"""
import os
import signal
import subprocess
import sys
import threading
from collections import deque
from pathlib import Path

from src.core.config_manager.config_models import SimInfo
from src.core.sim_manager.sim_unit.base import SimUnit
from src.core.utils.constant import constant


class LocalSimUnit(SimUnit):

    def __init__(self, sim_info: SimInfo, stdout_path: Path, stderr_path: Path, stats_path):
        super().__init__(sim_info, stdout_path, stderr_path, stats_path)
        self.sim_process = None
        self.stdout_handle = open(self.stdout_path, "w", encoding="utf-8")
        self.stderr_handle = open(self.stderr_path, "w", encoding="utf-8")
        self.stats_handle = open(self.stats_path, "w", encoding="utf-8")
        # 控制台输出到本地的线程
        self.stdout_thread = None
        self.stderr_thread = None

    def _send_kill_signal(self, force_kill=False):
        """
        结束当前仿真进程
        :param force_kill: 是否强制
        :return:
        """
        process = self.sim_process

        try:
            pgid = os.getpgid(process.pid)
        except (ProcessLookupError, AttributeError):
            pgid = None

        if pgid is not None:
            sig = signal.SIGKILL if force_kill else signal.SIGTERM
            os.killpg(pgid, sig)
        else:
            # 根据信号类型调用 subprocess 对应方法
            if force_kill:
                process.kill()
            else:
                process.terminate()

        process.wait(timeout=5)

    def _process_stdout_stream(self, stdout_input, stdout_output, console_output, stats_output):

        try:
            for line in stdout_input:
                if constant.STATS_MARKER in line:
                    stats_output.write(line)
                    stats_output.flush()
                    continue  # 匹配到 stats 就不执行后续写入，逻辑更清晰

                # Ramulator prints one debug line per tiny async advance in this setup.
                # Keeping those lines makes Python log forwarding dominate wall time.
                if " [D] " in line or "advancing time (async)" in line:
                    continue

                stdout_output.write(line)
                stdout_output.flush()
                if self.sim_info.log_to_console:
                    console_output.write(line)
        finally:
            stdout_input.close()

    def _process_stderr_stream(self, stderr_input, stderr_output, console_output):

        try:
            for line in stderr_input:
                stderr_output.write(line)
                stderr_output.flush()
                if self.sim_info.log_to_console:
                    console_output.write(line)
        finally:
            stderr_input.close()

    def _prepare_execution_context(self):
        """
        准备命令行参数和环境变量
        """
        exec_cmd = [self.sim_info.binary, *self.sim_info.binary_args]
        env = {**os.environ, **self.sim_info.env}
        env["LD_LIBRARY_PATH"] = self._merged_library_path(env.get("LD_LIBRARY_PATH", ""))
        return exec_cmd, env

    @staticmethod
    def _repo_root() -> Path:
        return Path(__file__).resolve().parents[4]

    @classmethod
    def _default_library_paths(cls) -> list[str]:
        root = cls._repo_root()
        candidates = [
            root / "bin",
            root / "sims/ramulator2/build",
            root / "sims/ramulator2/build/src",
            root / "sims/ramulator2",
            root / "sims/ns-3-ub/build/lib",
            root / "sims/ns-3-ub/build-user/lib",
            root / "local_lib",
        ]
        return [str(path) for path in candidates if path.exists()]

    @classmethod
    def _merged_library_path(cls, current: str) -> str:
        paths = cls._default_library_paths()
        if current:
            paths.append(current)
        return ":".join(paths)

    @staticmethod
    def _is_elf(path: Path) -> bool:
        try:
            with path.open("rb") as f:
                return f.read(4) == b"\x7fELF"
        except OSError:
            return False

    @staticmethod
    def _resolve_binary(binary: str) -> Path:
        path = Path(binary)
        if not path.is_absolute():
            path = Path.cwd() / path
        return path

    def _check_dynamic_libraries(self, exec_cmd: list, env: dict) -> None:
        binary = self._resolve_binary(exec_cmd[0])
        if not binary.exists() or not self._is_elf(binary):
            return
        try:
            result = subprocess.run(
                ["ldd", str(binary)],
                env=env,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
                check=False,
            )
        except FileNotFoundError:
            return
        if "not found" not in result.stdout:
            return
        missing = "\n".join(
            line.strip() for line in result.stdout.splitlines()
            if "not found" in line
        )
        raise RuntimeError(
            f"Missing shared libraries for {binary}:\n{missing}\n"
            "Run `bash sims/ramulator2_adapter/build.sh` from the UBSIM repo root "
            "and make sure runtime packages such as libyaml-cpp are installed."
        )

    def _start_with_log(self, exec_cmd: list, env: dict) -> tuple:
        """
        启动仿真器并输出到日志。

        :param exec_cmd: 执行命令
        :param env: 环境变量
        :return: (proc, stdout_thread, stderr_thread) 元组
        """
        self.logger.debug("Console mirroring enabled.")
        proc = subprocess.Popen(
            exec_cmd,
            env=env,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            start_new_session=True,
            text=True,
            bufsize=1,
            shell=False
        )
        stdout_thread = threading.Thread(
            target=self._process_stdout_stream,
            args=(proc.stdout, self.stdout_handle, sys.stdout, self.stats_handle),
            daemon=True,
        )
        stderr_thread = threading.Thread(
            target=self._process_stderr_stream,
            args=(proc.stderr, self.stderr_handle, sys.stderr),
            daemon=True,
        )
        stdout_thread.start()
        stderr_thread.start()
        return proc, stdout_thread, stderr_thread

    def is_alive(self):
        if self.sim_process is None:
            return False
        return self.sim_process.poll() is None

    def returncode(self):
        if self.sim_process is None:
            return None
        return self.sim_process.poll()

    def stderr_tail(self, lines: int = 20) -> str:
        try:
            with self.stderr_path.open("r", encoding="utf-8", errors="replace") as f:
                return "".join(deque(f, maxlen=lines)).strip()
        except OSError:
            return ""

    def start(self):
        """
        启动仿真器，记录一些进程信息，以便状态监测、信息记录以及后期处理
        :return:
        """
        exec_cmd, env = self._prepare_execution_context()

        self.logger.info(f"Starting simulator {self.sim_info.name} (binary: {self.sim_info.binary}, args: {' '.join(self.sim_info.binary_args)})")
        self.logger.debug("CMD: %s.", ' '.join(exec_cmd))
        self.logger.debug("Stdout file: %s.", self.stdout_path)
        self.logger.debug("Stderr file: %s.", self.stderr_path)

        self._check_dynamic_libraries(exec_cmd, env)
        proc, stdout_thread, stderr_thread = self._start_with_log(
            exec_cmd, env
        )

        self.logger.info("Simulator started (PID: %s)", proc.pid)

        self.sim_process = proc
        self.stdout_thread = stdout_thread
        self.stderr_thread = stderr_thread

    def terminate(self):
        self.logger.info("Terminating...")
        try:
            self._send_kill_signal(force_kill=False)
        except subprocess.TimeoutExpired:
            self.logger.warning("Timeout when terminating.")

    def kill(self):
        self.logger.info("Killing...")
        self._send_kill_signal(force_kill=True)

    def cleanup(self):
        """
        在主线程退出之前，关闭日志线程，防止"僵尸线程"、内存泄漏、日志丢失
        :return:
        """
        self.logger.info("Resource cleaning up...")
        if self.stdout_thread:
            self.stdout_thread.join(timeout=constant.THREAD_JOIN_TIMEOUT)
        if self.stderr_thread:
            self.stderr_thread.join(timeout=constant.THREAD_JOIN_TIMEOUT)
        self.stdout_handle.close()
        self.stderr_handle.close()
        self.stats_handle.close()
        self.logger.info("Cleanup completed, resources have released.")
