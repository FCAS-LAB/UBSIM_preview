#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.

import unittest
from pathlib import Path


class TestNs3ControlBridgePackaging(unittest.TestCase):
    def setUp(self):
        self.repo = Path(__file__).resolve().parents[3]
        self.adapter_dir = self.repo / "sims" / "ns3ub_adapter"

    def test_control_bridge_sources_are_packaged_for_ns3_build(self):
        cmake = (self.adapter_dir / "CMakeLists.txt").read_text(encoding="utf-8")
        build_sh = (self.adapter_dir / "build.sh").read_text(encoding="utf-8")

        self.assertIn("ubsim-gm-gw-control.cc", cmake)
        self.assertIn("ubsim-gm-gw-control.h", cmake)
        self.assertIn("ubsim-gm-gw-control.cc", build_sh)
        self.assertIn("ubsim-gm-gw-control.h", build_sh)
        self.assertIn("ub-ubsim-host.cc", build_sh)
        self.assertIn('git -C "$TARGET_DIR" submodule update --init --recursive', build_sh)

    def test_ns3_patch_exposes_control_endpoint_argument(self):
        patch = (self.adapter_dir / "ns3ub.patch").read_text(encoding="utf-8")

        self.assertIn("--control-endpoint", patch)
        self.assertIn("GmGwNetworkControlBridge::Get()", patch)
        self.assertIn("gmGwBridge.Serve()", patch)

    def test_scratch_template_contains_complete_control_flow(self):
        source = (self.adapter_dir / "ub-ubsim-host.cc").read_text(encoding="utf-8")

        self.assertIn("--control-endpoint", source)
        self.assertIn("gmGwBridge.Serve();", source)
        self.assertIn("Simulator::Run();", source)
        self.assertIn("return 0;", source)


if __name__ == "__main__":
    unittest.main()
