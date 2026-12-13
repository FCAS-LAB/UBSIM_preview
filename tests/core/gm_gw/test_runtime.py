#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.

import unittest
from types import SimpleNamespace

from src.core.config_manager.config_models import SimInfo, SimulatorsConfig
from src.core.gm_gw.runtime import GmGwRuntime


class GmGwRuntimeTest(unittest.TestCase):
    def test_injects_gem5_control_args_before_guest_separator(self):
        gem5 = SimInfo(
            name="gem5-0",
            binary="/bin/gem5",
            binary_args=["--outdir=m5out", "run_ubsim_se.py", "--binary=app", "--", "-n", "10"],
            role="gem5",
        )
        network = SimInfo(name="ns3ub-0", binary="/bin/ns3", binary_args=[], role="network")
        config = SimulatorsConfig(
            simulator_instances=[gem5, network],
            gm_gw={
                "enabled": True,
                "gem5_quantum_ps": 1234,
                "gem5_control": {"bind_endpoint": "tcp://127.0.0.1:5555"},
                "network_control": {"endpoint": "tcp://127.0.0.1:34069"},
            },
        )

        runtime = GmGwRuntime(config, [])
        runtime._inject_gem5_control_args()

        separator = gem5.binary_args.index("--")
        script_args = gem5.binary_args[:separator]
        guest_args = gem5.binary_args[separator + 1:]

        self.assertIn("--gm-address", script_args)
        self.assertIn("tcp://127.0.0.1:5555", script_args)
        self.assertIn("--name", script_args)
        self.assertIn("gem5-0", script_args)
        self.assertIn("--default-quantum", script_args)
        self.assertIn("1234", script_args)
        self.assertEqual(guest_args, ["-n", "10"])

    def test_default_start_order_puts_network_before_gem5(self):
        gem5 = SimInfo(name="gem5-0", binary="/bin/gem5", role="gem5")
        ramulator = SimInfo(name="ramulator-0", binary="/bin/ramulator", role="ramulator")
        network = SimInfo(name="ns3ub-0", binary="/bin/ns3", role="network")
        config = SimulatorsConfig(
            simulator_instances=[gem5, ramulator, network],
            gm_gw={"enabled": True, "network_control": {"endpoint": "tcp://127.0.0.1:34069"}},
        )
        units = [
            SimpleNamespace(sim_info=gem5),
            SimpleNamespace(sim_info=ramulator),
            SimpleNamespace(sim_info=network),
        ]

        runtime = GmGwRuntime(config, units)
        ordered_names = [unit.sim_info.name for unit in runtime._ordered_units()]

        self.assertEqual(ordered_names, ["ns3ub-0", "ramulator-0", "gem5-0"])

    def test_validate_ready_requires_network_control_endpoint(self):
        config = SimulatorsConfig(
            simulator_instances=[
                SimInfo(name="gem5-0", binary="/bin/gem5", role="gem5"),
                SimInfo(name="ns3ub-0", binary="/bin/ns3", role="network"),
            ],
            gm_gw={"enabled": True},
        )

        runtime = GmGwRuntime(config, [])

        with self.assertRaisesRegex(RuntimeError, "network control bridge"):
            runtime._validate_ready()


if __name__ == "__main__":
    unittest.main()
