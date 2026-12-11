#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
远程执行组件
"""

import os
import shlex
import socket
import stat
import sys
import threading
import time
from pathlib import Path

from src.core.sim_manager.sim_unit.base import SimUnit
from src.core.utils.constant import constant
from src.core.utils.logger import get_logger

logger = get_logger("remote_sim")


def _load_paramiko():
    try:
        import paramiko  # type: ignore
    except ModuleNotFoundError as exc:
        raise RuntimeError("paramiko is required when running remote simulators") from exc
    return paramiko


class RemoteSimUnit(SimUnit):
    def __init__(self, sim_info, stdout_path: Path, stderr_path: Path, stats_path: Path):
        super().__init__(sim_info, stdout_path, stderr_path, stats_path)
        self.executor = SSHExecutor(
            host=sim_info.ip,
            user=sim_info.username,
            password=getattr(sim_info, 'password', None)
        )
        self.pid = None
        self.stdout_thread = None
        self.stderr_thread = None

    def _tail_to_local(self, remote_path: Path, local_stream):
        """
        实时将远程文件内容导向本地流（stdout 或 stderr）
        """
        # -f: 持续追踪; -n +1: 从第一行开始读
        cmd = f"tail -f -n +1 {shlex.quote(str(remote_path))}"

        # 必须开启 get_pty=True，否则 tail 的输出会被缓存
        stdin, stdout, stderr = self.executor.client.exec_command(cmd, get_pty=True)

        try:
            # 这里对应本地的 _tee_stream 逻辑
            for line in iter(stdout.readline, ""):
                local_stream.write(line)
                local_stream.flush()

        finally:
            stdin.close()
            stdout.close()
            stderr.close()

    def start(self):
        # 若远端已存在该文件，则停止上传
        if not self.executor.path_exists(self.sim_info.binary):
            # 启动仿真器，在远程执行文件之前，需要先同步本地文件至远端，路径保持不变
            self.executor.upload_file(self.sim_info.binary, self.sim_info.binary)

        # 转换命令列表，确保参数被正确引用
        exec_cmd = [self.sim_info.binary] + [arg for arg in self.sim_info.binary_args if arg and arg.strip()]

        self.logger.info(f"Starting remote simulator on {self.sim_info.ip}")
        try:
            self.pid = self.executor.run_background(
                exec_cmd, self.sim_info.env,
                self.stdout_path,
                self.stderr_path,
                self.stats_path
            )
            self.logger.info(f"Remote simulator started (PID: {self.pid})")
        except Exception as e:
            self.logger.error(f"Failed to start remote simulator: {e}")
            raise

        # 3. 参考本地逻辑：如果开启镜像，则启动两个线程 tail
        if self.sim_info.log_to_console:
            # 对应本地 stdout_thread
            self.logger.debug("Console mirroring enabled.")
            stdout_thread = threading.Thread(
                target=self._tail_to_local,
                args=(self.stdout_path, sys.stdout),
                daemon=True
            )
            # 对应本地 stderr_thread
            stderr_thread = threading.Thread(
                target=self._tail_to_local,
                args=(self.stderr_path, sys.stderr),
                daemon=True
            )

            stdout_thread.start()
            stderr_thread.start()
        else:
            self.logger.debug("Console mirroring disabled.")
            stdout_thread = None
            stderr_thread = None

        self.stdout_thread = stdout_thread
        self.stderr_thread = stderr_thread

    def is_alive(self):
        return self.executor.check_alive(self.pid) if self.pid else False

    def terminate(self):
        if self.pid:
            self.logger.info(f"Stopping simulator (SIGTERM)...")
            self.executor.send_kill_signal(self.pid, force=False)

    def kill(self):
        if self.pid:
            self.logger.info(f"Killing simulator (SIGKILL)...")
            self.executor.send_kill_signal(self.pid, force=True)

    def cleanup(self):
        """
        资源回收：拉取日志并关闭连接
        """
        self.logger.info(f"Cleaning up...")
        try:
            # 只有产生过 PID 才尝试拉取日志
            if self.pid:
                self.executor.download_file(str(self.stdout_path), str(self.stdout_path))
                self.executor.download_file(str(self.stderr_path), str(self.stderr_path))
                if self.stats_path:
                    self.executor.download_file(str(self.stats_path), str(self.stats_path))
                self.logger.info(f"Logs synced from remote: {self.stdout_path.name}")
        except Exception as e:
            self.logger.warning(f"Could not sync remote logs: {e}")
        finally:
            self.executor.close()
        if self.stdout_thread:
            self.stdout_thread.join(timeout=constant.THREAD_JOIN_TIMEOUT)
        if self.stderr_thread:
            self.stderr_thread.join(timeout=constant.THREAD_JOIN_TIMEOUT)
        self.logger.info("Cleanup completed, resources have released.")


class SSHExecutor:
    def __init__(self, host, user, password=None, port=constant.DEFAULT_HOST_PORT):
        """
        初始化SSH客户端并设置连接参数
        :param host: 主机
        :param user: 用户名
        :param password: 密码，默认为None
        :param port: 端口号，默认为22
        """
        self._paramiko = None
        self._client = None
        self._conn_params = {
            "hostname": host, "username": user,
            "password": password, "port": port, "timeout": 15
        }
        # 连接时 最大重试次数
        self._max_retries = 3
        # 连接时 重试时间间隔
        self._interval = 5

    @property
    def client(self):
        """
        精简重试逻辑：固定间隔重试
        :return: 客户端
        """
        # 1. 检查存活：若活跃直接返回
        if self._client is None:
            self._paramiko = _load_paramiko()
            self._client = self._paramiko.SSHClient()
            self._client.set_missing_host_key_policy(self._paramiko.AutoAddPolicy())

        transport = self._client.get_transport()
        if transport and transport.is_active():
            return self._client

        # 2. 重试循环
        for i in range(1, self._max_retries + 1):
            try:
                self._client.connect(**self._conn_params)
                # 连接成功后开启心跳，防止空闲断开
                self._client.get_transport().set_keepalive(30)
                return self._client

            except self._paramiko.AuthenticationException:
                # 生产红线：账号密码错误严禁重试，直接抛出，重试无意义
                raise

            except (self._paramiko.SSHException, socket.error, TimeoutError) as e:
                if i == self._max_retries:
                    raise  # 最后一次失败抛出异常

                # 记录日志或打印，等待固定间隔
                logger.warning("Connection failed (%s), will retry %s times in %ds (attempt %d)...", e,
                               self._max_retries - i,
                               self._interval)
                time.sleep(self._interval)

        raise ConnectionError("Failed to connect after multiple retries.")

    def _execute_and_check(self, cmd: str, timeout: int = 30) -> str:
        """
        封装检查逻辑
        :param cmd: 待执行命令
        :param timeout: 超时时间
        :return:
        """
        logger.debug("Executing: %s", cmd)
        _, stdout, stderr = self.client.exec_command(cmd, timeout=timeout)

        exit_status = stdout.channel.recv_exit_status()
        out_content = stdout.read().decode()
        err_content = stderr.read().decode()

        if exit_status != 0:
            raise RuntimeError(f"Command failed [Exit {exit_status}]: {err_content or out_content}")

        return out_content

    def path_exists(self, remote_path):
        """
        检测远程服务器上的路径（文件或文件夹）是否存在
        :param remote_path: 远程绝对路径
        :return: True 表示存在, False 表示不存在
        """
        # 使用 test -e 检查路径，如果存在则 echo 1
        # 使用单引号包裹路径防止空格引起解析错误
        cmd = f"test -e '{remote_path}' && echo '1' || echo '0'"

        # exec_command 会返回 stdin, stdout, stderr
        _, stdout, _ = self.client.exec_command(cmd)

        # 读取输出并去掉换行符
        result = stdout.read().decode().strip()

        return result == "1"

    def run_background(self, cmd_list: list[str], env, stdout_path: Path, stderr_path: Path, stats_path: Path = None) -> int:
        """
        远程、后台运行仿真器进程
        :param cmd_list: 命令列表
        :param env: 环境变量参数
        :param stdout_path: 标准输出路径
        :param stderr_path: 异常输出路径
        :param stats_path: 统计日志输出路径（可选）
        :return: 进程 PID
        """
        # 1. 预检：确保父目录存在
        self._execute_and_check(f"mkdir -p {shlex.quote(str(stdout_path.parent))}")

        # 2. 构造后台运行命令
        env_str = " ".join([f"{k}={shlex.quote(v)}" for k, v in env.items()])
        raw_cmd = " ".join(shlex.quote(arg) for arg in cmd_list)

        # 3. 构造重定向逻辑
        # 为安全起见，对变量进行转义处理
        stats_marker_keyword = constant.STATS_MARKER
        quoted_keyword = shlex.quote(stats_marker_keyword)
        quoted_stats_path = shlex.quote(str(stats_path))
        quoted_stdout_path = shlex.quote(str(stdout_path))
        quoted_stderr_path = shlex.quote(str(stderr_path))
        redirect_cmd = (
            f"| awk '{{ if ($0 ~ /{quoted_keyword}/) print > \"{quoted_stats_path}\"; "
            f"else print > \"{quoted_stdout_path}\"; fflush(); }}'"
        )


        # 模板化 shell 命令
        exec_cmd = (
            f"export {env_str} && "
            f"({raw_cmd} 2> {quoted_stderr_path} {redirect_cmd} < /dev/null & echo $!)"
        )

        # 4. 执行并解析 PID
        output = self._execute_and_check(exec_cmd)

        pid_str = output.strip()
        if not pid_str.isdigit():
            raise RuntimeError(f"Failed to capture remote PID. Raw output: {pid_str}")

        return int(pid_str)

    def check_alive(self, pid):
        """
        通过 kill -0 探测进程是否存在
        :param pid: 进程id
        :return: true 存活 ；false 已不存在
        """
        # kill -0 不会发送信号，仅检查权限和是否存在
        _, _, stderr = self.client.exec_command(f"kill -0 {pid}")
        return stderr.channel.recv_exit_status() == 0

    def send_kill_signal(self, pid, force=False):
        """
        优先尝试杀掉进程组（通过负 PID），失败则杀掉单个进程
        :param pid: 进程id
        :param force: 是否强制
        :return:
        """
        sig = "-9" if force else "-15"
        self.client.exec_command(f"kill {sig} -{pid} || kill {sig} {pid}")

    def download_file(self, remote_path: str, local_path: str):
        """
        使用内置 SFTP 下载文件
        :param remote_path: 远程路径
        :param local_path: 本地路径
        :return:
        """
        sftp = self.client.open_sftp()
        try:
            # 确保本地路径的父目录存在
            os.makedirs(os.path.dirname(local_path), exist_ok=True)
            sftp.get(remote_path, local_path)
        finally:
            sftp.close()

    def close(self):
        """
        释放 SSH 连接资源
        """
        if self._client:
            self._client.close()

    def upload_file(self, local_path: str, remote_path: str):
        """
        上传单个文件并赋予执行权限
        :param local_path: 本地文件的路径
        :param remote_path: 远程文件的路径
        :return:
        """
        sftp = self.client.open_sftp()
        try:
            logger.debug(f"SFTP: Uploading {local_path} -> {remote_path}")
            # 确保远程父目录存在
            remote_dir = os.path.dirname(remote_path)
            stdin, stdout, stderr = self.client.exec_command(f"mkdir -p {shlex.quote(remote_dir)}")

            # 阻塞至目录创建成功，避免上传文件报错：
            stdout.channel.recv_exit_status()

            sftp.put(local_path, remote_path)
            # 赋予执行权限 (chmod +x)
            sftp.chmod(remote_path, stat.S_IRWXU | stat.S_IRGRP | stat.S_IXGRP | stat.S_IROTH)
        finally:
            sftp.close()
