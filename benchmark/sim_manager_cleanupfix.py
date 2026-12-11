#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
"""
仿真器管理组件，负责启停等操作
"""
import time
import os
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

from src.core.config_manager.config_models import SimulatorsConfig
from src.core.sim_manager.sim_unit.sim_unit_factory import SimUnitFactory
from src.core.utils.constant import constant
from src.core.utils.logger import get_logger

logger = get_logger("sim_manager")


class SimManager:

    def __init__(self, simulators_config: SimulatorsConfig, run_dir: Path):
        """
        Manager初始化
        :param simulators_config: 上层整合后的仿真器数据
        """
        self.run_dir = run_dir
        self.simulators_config = simulators_config
        self.sim_units = SimUnitFactory.create_sim_units(simulators_config, self.run_dir)
        self.early_success_marker = os.environ.get("UBSIM_EARLY_SUCCESS_MARKER", "").strip()
        self.early_success_count = int(os.environ.get("UBSIM_EARLY_SUCCESS_COUNT", "0") or 0)
        logger.info(f"SimManager initialized with {len(self.sim_units)} simulators")

    def _early_success_reached(self) -> bool:
        if not self.early_success_marker or self.early_success_count <= 0:
            return False
        completed = 0
        for stdout_path in self.run_dir.glob("gem5-*.stdout.log"):
            try:
                if self.early_success_marker in stdout_path.read_text(
                    encoding="utf-8", errors="replace"
                ):
                    completed += 1
            except OSError:
                continue
        return completed >= self.early_success_count

    def run_gm_gw_controlled(self):
        """
        使用 GM/GW 按需同步模式运行当前 simulator 集合。
        """
        from src.core.gm_gw.runtime import GmGwRuntime

        runtime = GmGwRuntime(self.simulators_config, self.sim_units)
        try:
            return runtime.run()
        finally:
            runtime.close()

    def is_master_all_finished(self) -> bool:
        """
        查询主仿真器是否已结束
        :return:
        """
        for sim_unit in self.sim_units:
            if sim_unit.is_master() and sim_unit.is_alive():
                return False
        return True

    @staticmethod
    def _unit_failure_details(sim_unit) -> str:
        name = sim_unit.sim_info.name
        rc = sim_unit.returncode() if hasattr(sim_unit, "returncode") else None
        stderr = sim_unit.stderr_tail() if hasattr(sim_unit, "stderr_tail") else ""
        details = f"{name} exited unexpectedly with return code {rc}"
        if stderr:
            details += f"\nLast stderr lines for {name}:\n{stderr}"
        return details

    def _unexpected_failures(self) -> list[str]:
        failures = []
        for sim_unit in self.sim_units:
            rc = sim_unit.returncode() if hasattr(sim_unit, "returncode") else None
            if rc not in (None, 0):
                failures.append(self._unit_failure_details(sim_unit))
        return failures

    def _raise_if_any_sim_failed(self):
        failures = self._unexpected_failures()
        if failures:
            raise RuntimeError("\n\n".join(failures))

    def start_all_sims(self):
        """
        并行启动所有仿真器，同时开始仿真流程
        :return:
        """
        logger.info(f"Starting {len(self.sim_units)} simulators in parallel...")

        def _start_simulator(sim_unit):
            sim_unit.start()

        with ThreadPoolExecutor(max_workers=len(self.sim_units)) as executor:
            futures = {
                executor.submit(_start_simulator, unit): unit
                for unit in self.sim_units
            }
            failed_units = []
            for future in as_completed(futures):
                unit = futures[future]
                try:
                    future.result()
                except Exception as e:
                    logger.error(
                        f"Failed to start simulator {unit.sim_info.name}: {e}"
                    )
                    failed_units.append((unit.sim_info.name, e))

            if failed_units:
                details = "; ".join(
                    f"{name}: {e}" for name, e in failed_units
                )
                raise RuntimeError(
                    f"Failed to start {len(failed_units)} simulator(s): {details}"
                )

        logger.info("All simulators started successfully.")

    def wait_until_all_masters_finished(self):
        """
        等待所有主仿真器结束
        :return:
        """
        check_count = 0
        logger.info("Waiting for all master simulators to finish...")
        while not self.is_master_all_finished():
            if self._early_success_reached():
                logger.info(
                    "Early success marker reached in %d simulator logs. "
                    "Stopping simulators before distributed exit handshake.",
                    self.early_success_count,
                )
                return
            time.sleep(constant.WAIT_RETRY_TIME_INTERVAL)
            try:
                self._raise_if_any_sim_failed()
            except RuntimeError:
                self.stop_all_sims()
                raise
            check_count += 1
            if check_count % 5 == 0:  # 每隔一段时间
                logger.info("Still waiting for master simulators to finish...")
        self._raise_if_any_sim_failed()
        logger.info("All master simulators finished.")

    def stop_all_sims(self):
        """
        并行停止所有仿真器
        :return:
        """
        logger.info(f"Stopping {len(self.sim_units)} simulators in parallel...")
        stop_results = []

        def _stop_simulator(sim_unit) -> bool:
            # 走到这一步，有些仿真器已经结束了，可跳过
            if not sim_unit.is_alive():
                return False

            try:
                sim_unit.terminate()
            except Exception as e:
                logger.warning(f"Exception occurred during terminate: {e}. Proceeding to force kill.")
                time.sleep(constant.WAIT_RETRY_TIME_INTERVAL)

            # 如果进程还残留着，尝试强制杀死
            if sim_unit.is_alive():
                logger.info("Since simulator remained active, will try force kill.")
                sim_unit.kill()

            return sim_unit.is_alive()

        def check_simulator_alive_status(future, unit):
            still_alive = future.result()
            stop_results.append((unit, still_alive))

        with ThreadPoolExecutor(max_workers=len(self.sim_units)) as executor:
            futures = {
                executor.submit(_stop_simulator, unit): unit
                for unit in self.sim_units
            }
            for future in as_completed(futures):
                unit = futures[future]
                try:
                    check_simulator_alive_status(future, unit)
                except Exception as e:
                    logger.warning(f"Error stopping simulator {unit.sim_info.name}: {e}")
                    stop_results.append((unit, True))

        # 统一打印汇总信息
        for unit, still_alive in stop_results:
            if still_alive:
                logger.info(f"Simulator {unit.sim_info.name} still alive after stop attempt.")
            else:
                logger.info(f"Simulator {unit.sim_info.name} stopped successfully.")

        # 若有未成功关闭的则抛出异常
        failed_units = [
            unit for unit, still_alive in stop_results
            if still_alive
        ]
        critical_failures = [unit for unit in failed_units if unit.is_master()]
        non_master_failures = [unit for unit in failed_units if not unit.is_master()]
        if critical_failures and not self.early_success_marker:
            details = "; ".join(str(unit.sim_info.name) for unit in critical_failures)
            raise RuntimeError(
                f"Failed to stop {len(critical_failures)} master simulator(s): {details}"
            )
        if non_master_failures:
            logger.warning(
                "Cleanup left non-master simulator(s) alive: %s",
                "; ".join(str(unit.sim_info.name) for unit in non_master_failures),
            )

        logger.info("All stop commands have been dispatched and processed.")

    def cleanup(self):
        """
        并行执行所有仿真器结束后的清理动作
        :return:
        """
        logger.info("Starting cleanup process...")

        def _cleanup_simulator(sim_unit):
            sim_unit.cleanup()

        with ThreadPoolExecutor(max_workers=len(self.sim_units)) as executor:
            futures = {
                executor.submit(_cleanup_simulator, unit): unit
                for unit in self.sim_units
            }
            for future in as_completed(futures):
                unit = futures[future]
                try:
                    future.result()
                except Exception as e:
                    logger.warning(f"Failed to cleanup sim_unit {unit.sim_info.name}: {e}")

        logger.info("All cleanup completed, program exits.")
