#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.

import unittest
from types import SimpleNamespace

from src.core.gm_gw import (
    SimulatorRole,
    clients_from_simulators_config,
    coordinator_config_from_dict,
    is_gm_gw_enabled,
    parse_simulator_role,
)


class GmGwConfigTest(unittest.TestCase):
    def test_parse_explicit_role_aliases(self):
        self.assertEqual(parse_simulator_role("gem5"), SimulatorRole.GEM5)
        self.assertEqual(parse_simulator_role("ns3ub"), SimulatorRole.NETWORK)
        self.assertEqual(parse_simulator_role("ramulator2"), SimulatorRole.RAMULATOR)
        self.assertEqual(parse_simulator_role("unknown-role"), SimulatorRole.OTHER)

    def test_infers_role_from_name_or_binary(self):
        self.assertEqual(
            parse_simulator_role(None, SimpleNamespace(name="gem5-0", binary="/path/gem5.opt")),
            SimulatorRole.GEM5,
        )
        self.assertEqual(
            parse_simulator_role(None, SimpleNamespace(name="network", binary="/path/ns3.44-demo")),
            SimulatorRole.NETWORK,
        )

    def test_clients_from_simulators_config_preserves_names_and_roles(self):
        config = SimpleNamespace(simulator_instances=[
            SimpleNamespace(name="host_main", binary="/bin/gem5", role="gem5"),
            SimpleNamespace(name="ns3ub-0", binary="/bin/ns3", role="network"),
        ])

        clients = clients_from_simulators_config(config)

        self.assertEqual([client.name for client in clients], ["host_main", "ns3ub-0"])
        self.assertEqual([client.role for client in clients], [SimulatorRole.GEM5, SimulatorRole.NETWORK])

    def test_coordinator_config_from_dict_accepts_aliases(self):
        config = coordinator_config_from_dict({
            "advance_quantum_ps": 123,
            "max_iterations": 4,
            "timeout_sec": 5,
            "idle_sleep_sec": 0.25,
        })

        self.assertEqual(config.gem5_quantum_ps, 123)
        self.assertEqual(config.max_iterations, 4)
        self.assertEqual(config.wall_timeout_sec, 5.0)
        self.assertEqual(config.idle_sleep_sec, 0.25)

    def test_is_gm_gw_enabled_reads_compiled_config(self):
        self.assertTrue(is_gm_gw_enabled(SimpleNamespace(gm_gw={"enabled": True})))
        self.assertFalse(is_gm_gw_enabled(SimpleNamespace(gm_gw={"enabled": False})))
        self.assertFalse(is_gm_gw_enabled(SimpleNamespace()))


if __name__ == "__main__":
    unittest.main()
