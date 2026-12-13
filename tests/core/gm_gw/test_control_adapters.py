#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.

import unittest

from src.core.gm_gw import (
    DictGem5ControlAdapter,
    DictNetworkControlAdapter,
    NetworkAdvanceReason,
    SimulatorClient,
    SimulatorRole,
    SimulatorState,
)


class FakeTransport:
    def __init__(self, replies):
        self.replies = list(replies)
        self.calls = []

    def request(self, target, message_type, **fields):
        self.calls.append((target, message_type, fields))
        if not self.replies:
            raise AssertionError("No fake replies left")
        return self.replies.pop(0)


class FakeBatchTransport(FakeTransport):
    def request_many(self, targets, message_type, **fields):
        self.calls.append((list(targets), message_type, fields))
        replies = {}
        for target in targets:
            if not self.replies:
                raise AssertionError("No fake replies left")
            replies[target] = self.replies.pop(0)
        return replies


class DictGem5ControlAdapterTest(unittest.TestCase):
    def test_advance_maps_reply_to_simulator_client(self):
        transport = FakeTransport([
            {"name": "host_main", "state": "PAUSED", "sim_time": "10", "exit_cause": "limit reached"}
        ])
        adapter = DictGem5ControlAdapter(transport, time_scale_to_ps=1000)
        client = SimulatorClient("host_main", SimulatorRole.GEM5, SimulatorState.PAUSED, sim_time_ps=0)

        updated = adapter.advance(client, 5000)

        self.assertEqual(transport.calls, [("host_main", "CTRL_ADVANCE", {"ticks": 5})])
        self.assertEqual(updated.name, "host_main")
        self.assertEqual(updated.state, SimulatorState.PAUSED)
        self.assertEqual(updated.sim_time_ps, 10000)
        self.assertEqual(updated.safe_time_ps, 10000)
        self.assertEqual(updated.last_reply["exit_cause"], "limit reached")


    def test_advance_many_uses_batch_transport(self):
        transport = FakeBatchTransport([
            {"name": "host0", "state": "PAUSED", "sim_time": "10"},
            {"name": "host1", "state": "FINISHED", "sim_time": "20"},
        ])
        adapter = DictGem5ControlAdapter(transport, time_scale_to_ps=1000)
        clients = [
            SimulatorClient("host0", SimulatorRole.GEM5),
            SimulatorClient("host1", SimulatorRole.GEM5),
        ]

        updated = adapter.advance_many(clients, 5000)

        self.assertEqual(transport.calls, [(["host0", "host1"], "CTRL_ADVANCE", {"ticks": 5})])
        self.assertEqual([client.name for client in updated], ["host0", "host1"])
        self.assertEqual(updated[0].sim_time_ps, 10000)
        self.assertEqual(updated[1].state, SimulatorState.FINISHED)

    def test_unknown_state_becomes_error(self):
        transport = FakeTransport([{"name": "host_main", "state": "BROKEN", "sim_time": "0"}])
        adapter = DictGem5ControlAdapter(transport)
        client = SimulatorClient("host_main", SimulatorRole.GEM5)

        updated = adapter.advance(client, 1)

        self.assertEqual(updated.state, SimulatorState.ERROR)


class DictNetworkControlAdapterTest(unittest.TestCase):
    def test_query_status_maps_reference_ns3_fields(self):
        transport = FakeTransport([
            {
                "sim_time": "12",
                "work_pending": "1",
                "pending_tasks": "2",
                "ready_deliveries": "0",
                "arrived_host0": "1",
                "arrived_host1": "0",
            }
        ])
        adapter = DictNetworkControlAdapter(transport, target="ns3", time_scale_to_ps=1000)

        status = adapter.query_status()

        self.assertEqual(status.sim_time_ps, 12000)
        self.assertTrue(status.work_pending)
        self.assertTrue(status.has_host_visible_arrival)
        self.assertEqual(status.pending_tasks, 2)

    def test_advance_until_sends_delta_ticks(self):
        transport = FakeTransport([
            {"sim_time": "10", "work_pending": "1", "pending_tasks": "1"},
            {"result": "ARRIVAL", "sim_time": "15", "work_pending": "1", "ready_deliveries": "1"},
        ])
        adapter = DictNetworkControlAdapter(transport, target="ns3", time_scale_to_ps=1000)

        result = adapter.advance_until(20000)

        self.assertEqual(transport.calls[0], ("ns3", "CTRL_QUERY", {}))
        self.assertEqual(transport.calls[1], ("ns3", "CTRL_START_NET", {"ticks": 10}))
        self.assertEqual(result.reason, NetworkAdvanceReason.ARRIVAL)
        self.assertEqual(result.sim_time_ps, 15000)
        self.assertEqual(result.ready_deliveries, 1)

    def test_advance_until_idle_skips_start_command(self):
        transport = FakeTransport([{"sim_time": "10", "work_pending": "0", "pending_tasks": "0"}])
        adapter = DictNetworkControlAdapter(transport, target="ns3", time_scale_to_ps=1000)

        result = adapter.advance_until(20000)

        self.assertEqual(result.reason, NetworkAdvanceReason.IDLE)
        self.assertEqual(transport.calls, [("ns3", "CTRL_QUERY", {})])


if __name__ == "__main__":
    unittest.main()
