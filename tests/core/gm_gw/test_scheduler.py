#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.

import unittest

from src.core.gm_gw import (
    CoordinatorConfig,
    GlobalWatermarkCoordinator,
    NetworkAdvanceReason,
    NetworkAdvanceResult,
    NetworkStatus,
    SimulatorClient,
    SimulatorRole,
    SimulatorState,
)


class FakeGem5Adapter:
    def __init__(self):
        self.calls = []

    def advance(self, client, quantum_ps):
        self.calls.append((client.name, quantum_ps))
        client.sim_time_ps += quantum_ps
        client.safe_time_ps = client.sim_time_ps
        client.state = SimulatorState.PAUSED
        return client


class FakeNetworkAdapter:
    def __init__(self, status=None, result=None):
        self.status = status or NetworkStatus()
        self.result = result
        self.boundaries = []

    def query_status(self):
        return self.status

    def advance_until(self, boundary_ps):
        self.boundaries.append(boundary_ps)
        if self.result is not None:
            return self.result
        self.status.sim_time_ps = boundary_ps
        return NetworkAdvanceResult(NetworkAdvanceReason.BOUNDARY, boundary_ps)


class GlobalWatermarkCoordinatorTest(unittest.TestCase):
    def test_watermark_uses_min_active_host_and_skips_finished(self):
        clients = [
            SimulatorClient("host_main", SimulatorRole.GEM5, SimulatorState.PAUSED, sim_time_ps=300),
            SimulatorClient("host_calc", SimulatorRole.GEM5, SimulatorState.PAUSED, sim_time_ps=120),
            SimulatorClient("finished", SimulatorRole.GEM5, SimulatorState.FINISHED, sim_time_ps=20),
        ]
        coordinator = GlobalWatermarkCoordinator(clients)

        self.assertEqual(coordinator.compute_global_watermark_ps(), 120)

    def test_watermark_is_monotonic(self):
        client = SimulatorClient("host_main", SimulatorRole.GEM5, SimulatorState.PAUSED, sim_time_ps=300)
        coordinator = GlobalWatermarkCoordinator([client])

        self.assertEqual(coordinator.compute_global_watermark_ps(), 300)
        client.sim_time_ps = 100
        client.safe_time_ps = 100

        self.assertEqual(coordinator.compute_global_watermark_ps(), 300)

    def test_network_idle_is_not_advanced(self):
        network = FakeNetworkAdapter(status=NetworkStatus(sim_time_ps=10, work_pending=False))
        host = SimulatorClient("host_main", SimulatorRole.GEM5, SimulatorState.PAUSED, sim_time_ps=100)
        coordinator = GlobalWatermarkCoordinator([host], network_adapter=network)

        result = coordinator.advance_network_on_demand(network.query_status(), 100)

        self.assertEqual(result.reason, NetworkAdvanceReason.IDLE)
        self.assertEqual(network.boundaries, [])

    def test_network_with_ready_arrival_is_not_advanced_again(self):
        status = NetworkStatus(
            sim_time_ps=10,
            work_pending=True,
            has_host_visible_arrival=True,
            ready_deliveries=1,
        )
        network = FakeNetworkAdapter(status=status)
        host = SimulatorClient("host_main", SimulatorRole.GEM5, SimulatorState.PAUSED, sim_time_ps=100)
        coordinator = GlobalWatermarkCoordinator([host], network_adapter=network)

        result = coordinator.advance_network_on_demand(network.query_status(), 100)

        self.assertEqual(result.reason, NetworkAdvanceReason.ARRIVAL)
        self.assertEqual(network.boundaries, [])

    def test_network_pending_work_advances_until_watermark(self):
        status = NetworkStatus(sim_time_ps=10, work_pending=True, pending_tasks=1)
        network = FakeNetworkAdapter(
            status=status,
            result=NetworkAdvanceResult(NetworkAdvanceReason.ARRIVAL, sim_time_ps=80, ready_deliveries=1),
        )
        host = SimulatorClient("host_main", SimulatorRole.GEM5, SimulatorState.PAUSED, sim_time_ps=100)
        coordinator = GlobalWatermarkCoordinator([host], network_adapter=network)

        result = coordinator.advance_network_on_demand(network.query_status(), 100)

        self.assertEqual(result.reason, NetworkAdvanceReason.ARRIVAL)
        self.assertEqual(network.boundaries, [100])

    def test_run_once_advances_only_active_hosts(self):
        gem5 = FakeGem5Adapter()
        network = FakeNetworkAdapter(status=NetworkStatus(sim_time_ps=0, work_pending=False))
        clients = [
            SimulatorClient("host_main", SimulatorRole.GEM5, SimulatorState.PAUSED, sim_time_ps=0),
            SimulatorClient("host_calc", SimulatorRole.GEM5, SimulatorState.FINISHED, sim_time_ps=0),
        ]
        coordinator = GlobalWatermarkCoordinator(
            clients,
            gem5_adapter=gem5,
            network_adapter=network,
            config=CoordinatorConfig(gem5_quantum_ps=50),
        )

        step = coordinator.run_once()

        self.assertEqual(step.advanced_hosts, ["host_main"])
        self.assertEqual(gem5.calls, [("host_main", 50)])


if __name__ == "__main__":
    unittest.main()
