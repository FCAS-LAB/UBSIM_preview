#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.

"""Tests for ConfigCompiler - facade for complete configuration compilation workflow."""

import json
import tempfile
import unittest
from pathlib import Path

from src.core.config_manager.config_compiler import ConfigCompiler
from src.core.config_manager.config_models import SimulatorsConfig, SimInfo
from src.core.utils.constant import constant


class TestConfigCompiler(unittest.TestCase):
    """Test suite for ConfigCompiler facade class."""

    def setUp(self):
        """Create temporary directory for testing."""
        self._temp_dir = tempfile.TemporaryDirectory()
        self.addCleanup(self._temp_dir.cleanup)

        # Create sample config file
        self.sample_config_data = {
            "global_defaults": {
                "queue_entry_bytes": 2048,
                "queue_entries": 8192,
                "link_latency": 100000,
                "sync_interval": 100000
            },
            "hosts": {
                "h1": {"ip": "192.168.1.10"},
                "h2": {"ip": "192.168.1.11"}
            },
            "simulators": {
                "simA": {
                    "host": "h1",
                    "binary": "/bin/simA",
                    "is_master": True,
                    "env": {"DEBUG_LEVEL": "3"}
                },
                "simB": {
                    "host": "h2",
                    "binary": "/bin/simB"
                }
            },
            "connections": [
                ["simA", 0, "simB", 8]
            ]
        }
        self.sample_config_file = self._create_config_file(self.sample_config_data)

        # Create minimal config file
        self.minimal_config_data = {
            "hosts": {
                "h1": {"ip": "127.0.0.1"}
            },
            "simulators": {
                "simA": {
                    "host": "h1",
                    "binary": "/bin/simA"
                }
            },
            "connections": []
        }
        self.minimal_config_file = self._create_config_file(self.minimal_config_data, "minimal_config.json")

    def _create_config_file(self, config_data, filename="test_config.json"):
        """Create a temporary JSON config file for testing."""
        config_file = Path(self._temp_dir.name) / filename
        with open(config_file, "w", encoding="utf-8") as f:
            json.dump(config_data, f)
        return str(config_file)

    def test_full_compilation_success(self):
        """Test complete compilation workflow from file to SimulatorsConfig."""
        compiler = ConfigCompiler(self.sample_config_file)

        result = compiler.compile()

        self.assertIsInstance(result, SimulatorsConfig)
        self.assertEqual(len(result.simulator_instances), 2)

    def test_compile_returns_simulators_config(self):
        """Test that compile returns proper SimulatorsConfig object."""
        compiler = ConfigCompiler(self.sample_config_file)

        result = compiler.compile()

        self.assertIsInstance(result, SimulatorsConfig)
        self.assertTrue(hasattr(result, "simulator_instances"))
        self.assertIsInstance(result.simulator_instances, list)

    def test_compile_preserves_simulator_environment(self):
        """Test that user-defined environment variables are preserved."""
        compiler = ConfigCompiler(self.sample_config_file)

        result = compiler.compile()

        instances = {item.name: item for item in result.simulator_instances}
        sim_a = instances["simA"]

        self.assertIsNotNone(sim_a.env)
        self.assertIn("DEBUG_LEVEL", sim_a.env)
        self.assertEqual(sim_a.env["DEBUG_LEVEL"], "3")

    def test_compile_adds_ubsim_ports_env(self):
        """Test that UBSIM_PORTS environment variable is added."""
        compiler = ConfigCompiler(self.sample_config_file)

        result = compiler.compile()

        instances = {item.name: item for item in result.simulator_instances}

        self.assertIn(constant.SIM_ENV_KEY, instances["simA"].env)
        self.assertIn(constant.SIM_ENV_KEY, instances["simB"].env)

    def test_compile_bind_connect_modes(self):
        """Test that bind/connect modes are correctly set for connections."""
        compiler = ConfigCompiler(self.sample_config_file)

        result = compiler.compile()

        instances = {item.name: item for item in result.simulator_instances}
        sim_a_env = instances["simA"].env[constant.SIM_ENV_KEY]
        sim_b_env = instances["simB"].env[constant.SIM_ENV_KEY]

        self.assertIn("mode=bind", sim_a_env)
        self.assertIn("mode=connect", sim_b_env)

    def test_compile_port_names(self):
        """Test that port names match connection port numbers."""
        compiler = ConfigCompiler(self.sample_config_file)

        result = compiler.compile()

        instances = {item.name: item for item in result.simulator_instances}
        sim_a_env = instances["simA"].env[constant.SIM_ENV_KEY]
        sim_b_env = instances["simB"].env[constant.SIM_ENV_KEY]

        self.assertIn("name=mem-0", sim_a_env)
        self.assertIn("name=mem-8", sim_b_env)

    def test_compile_multiple_connections(self):
        """Test compilation with multiple topological connections."""
        config_data = {
            "hosts": {"h1": {"ip": "127.0.0.1"}},
            "simulators": {
                "simA": {"host": "h1", "binary": "/bin/a"},
                "simB": {"host": "h1", "binary": "/bin/b"},
                "simC": {"host": "h1", "binary": "/bin/c"}
            },
            "connections": [
                ["simA", 0, "simB", 0],
                ["simA", 1, "simC", 0]
            ]
        }
        config_file = self._create_config_file(config_data, "multi_conn_config.json")

        compiler = ConfigCompiler(config_file)
        result = compiler.compile()

        instances = {item.name: item for item in result.simulator_instances}
        sim_a_env = instances["simA"].env[constant.SIM_ENV_KEY]

        self.assertIn("|", sim_a_env)
        self.assertEqual(sim_a_env.count("|"), 1)

    def test_compile_with_global_defaults(self):
        """Test that global defaults are applied during compilation."""
        compiler = ConfigCompiler(self.sample_config_file)

        result = compiler.compile()

        self.assertIsNotNone(compiler.defaults)
        self.assertEqual(compiler.defaults["queue_entry_bytes"], 2048)
        self.assertEqual(compiler.defaults["queue_entries"], 8192)

    def test_compile_creates_socket_directory(self):
        """Test that socket directory is created during compilation."""
        compiler = ConfigCompiler(self.sample_config_file)

        result = compiler.compile()

        socket_dir = compiler.socket_dir
        self.assertIsNotNone(socket_dir)
        self.assertTrue(Path(socket_dir).exists())

    def test_socket_dir_property(self):
        """Test that socket_dir property returns valid path."""
        compiler = ConfigCompiler(self.sample_config_file)

        compiler.compile()
        socket_dir = compiler.socket_dir

        self.assertIsInstance(socket_dir, str)
        self.assertNotEqual(socket_dir, "")

    def test_socket_dir_before_compile(self):
        """Test that socket_dir creates directory if accessed before compile."""
        compiler = ConfigCompiler(self.sample_config_file)

        socket_dir = compiler.socket_dir

        self.assertIsInstance(socket_dir, str)
        self.assertTrue(Path(socket_dir).exists())

    def test_cleanup_removes_socket_directory(self):
        """Test that cleanup method removes socket directory."""
        compiler = ConfigCompiler(self.sample_config_file)

        compiler.compile()
        socket_dir = compiler.socket_dir
        self.assertTrue(Path(socket_dir).exists())

        compiler.cleanup()
        self.assertFalse(Path(socket_dir).exists())

    def test_compile_with_empty_ip(self):
        """Test compilation with empty IP (local host)."""
        config_data = {
            "hosts": {
                "h1": {"ip": ""}
            },
            "simulators": {
                "simA": {
                    "host": "h1",
                    "binary": "/bin/simA"
                }
            }
        }
        config_file = self._create_config_file(config_data, "empty_ip_config.json")

        compiler = ConfigCompiler(config_file)
        result = compiler.compile()

        self.assertEqual(len(result.simulator_instances), 1)

    def test_compile_with_master_flag(self):
        """Test that is_master flag is preserved in output."""
        compiler = ConfigCompiler(self.sample_config_file)

        result = compiler.compile()

        instances = {item.name: item for item in result.simulator_instances}
        self.assertTrue(instances["simA"].is_master)
        self.assertFalse(instances["simB"].is_master)

    def test_compile_backward_compatibility_simple(self):
        """Test backward compatibility with minimal config structure."""
        compiler = ConfigCompiler(self.minimal_config_file)

        result = compiler.compile()

        self.assertIsInstance(result, SimulatorsConfig)
        self.assertEqual(len(result.simulator_instances), 1)

    def test_compile_with_env_type_conversion(self):
        """Test that env values are properly converted to strings."""
        config_data = {
            "hosts": {"h1": {"ip": "127.0.0.1"}},
            "simulators": {
                "simA": {
                    "host": "h1",
                    "binary": "/bin/sim",
                    "env": {
                        "NUM": 123,
                        "FLOAT": 3.14,
                        "BOOL": True
                    }
                }
            }
        }
        config_file = self._create_config_file(config_data, "env_conversion_config.json")

        compiler = ConfigCompiler(config_file)
        result = compiler.compile()

        instances = {item.name: item for item in result.simulator_instances}
        sim_env = instances["simA"].env

        self.assertEqual(sim_env["NUM"], "123")
        self.assertEqual(sim_env["FLOAT"], "3.14")
        self.assertEqual(sim_env["BOOL"], "True")

    def test_compile_preserves_defaults_for_output(self):
        """Test that global defaults are preserved in compiler state."""
        compiler = ConfigCompiler(self.sample_config_file)

        result = compiler.compile()

        self.assertIsNotNone(compiler.config)
        self.assertIsNotNone(compiler.defaults)
        self.assertIs(compiler.output_data, result)

    def test_multiple_compile_calls(self):
        """Test that multiple compile calls work correctly."""
        compiler = ConfigCompiler(self.sample_config_file)

        result1 = compiler.compile()
        socket_dir1 = compiler.socket_dir

        compiler.cleanup()
        result2 = compiler.compile()
        socket_dir2 = compiler.socket_dir

        self.assertIsInstance(result1, SimulatorsConfig)
        self.assertIsInstance(result2, SimulatorsConfig)
        self.assertNotEqual(socket_dir1, socket_dir2)

    def test_compile_with_ipv6_addresses(self):
        """Test compilation with IPv6 addresses."""
        config_data = {
            "hosts": {
                "h1": {"ip": "2001:db8::1"},
                "h2": {"ip": "fe80::1"}
            },
            "simulators": {
                "simA": {"host": "h1", "binary": "/bin/simA"},
                "simB": {"host": "h2", "binary": "/bin/simB"}
            },
            "connections": [["simA", 0, "simB", 0]]
        }
        config_file = self._create_config_file(config_data, "ipv6_config.json")

        compiler = ConfigCompiler(config_file)
        result = compiler.compile()

        self.assertEqual(len(result.simulator_instances), 2)

    def test_compile_with_no_connections(self):
        """Test compilation with no connections."""
        compiler = ConfigCompiler(self.minimal_config_file)

        result = compiler.compile()

        instances = {item.name: item for item in result.simulator_instances}
        sim_a = instances["simA"]

        env = sim_a.env if sim_a.env else {}
        self.assertTrue(constant.SIM_ENV_KEY not in env or env.get(constant.SIM_ENV_KEY, "") == "")

    def test_compile_socket_subdir_naming(self):
        """Test that socket subdirectory follows naming convention."""
        compiler = ConfigCompiler(self.sample_config_file)

        result = compiler.compile()
        socket_dir = compiler.socket_dir

        dir_name = Path(socket_dir).name
        self.assertTrue(dir_name.startswith("sock_"))
        self.assertEqual(len(dir_name), 13)

    def test_cleanup_when_no_socket_dir_exists(self):
        """Test cleanup method when socket directory doesn't exist."""
        compiler = ConfigCompiler(self.sample_config_file)

        compiler.compile()
        compiler.cleanup()

        # Second cleanup should not raise error
        compiler.cleanup()

    def test_config_and_defaults_populated(self):
        """Test that config and defaults are populated after compile."""
        compiler = ConfigCompiler(self.sample_config_file)

        self.assertIsNone(compiler.config)
        self.assertIsNone(compiler.defaults)

        compiler.compile()

        self.assertIsNotNone(compiler.config)
        self.assertIsNotNone(compiler.defaults)
        self.assertIn("hosts", compiler.config)
        self.assertIn("simulators", compiler.config)

    def test_simulator_info_attributes(self):
        """Test that SimInfo objects have all required attributes."""
        compiler = ConfigCompiler(self.sample_config_file)

        result = compiler.compile()

        sim_instance = result.simulator_instances[0]

        self.assertIsInstance(sim_instance, SimInfo)
        self.assertTrue(hasattr(sim_instance, "name"))
        self.assertTrue(hasattr(sim_instance, "binary"))
        self.assertTrue(hasattr(sim_instance, "ip"))
        self.assertTrue(hasattr(sim_instance, "env"))
        self.assertTrue(hasattr(sim_instance, "is_master"))
        self.assertTrue(hasattr(sim_instance, "role"))

    def test_compile_channels_endpoint_format(self):
        """Test that UBSIM_PORTS endpoint format is correct."""
        compiler = ConfigCompiler(self.sample_config_file)

        result = compiler.compile()

        instances = {item.name: item for item in result.simulator_instances}
        sim_a_env = instances["simA"].env[constant.SIM_ENV_KEY]

        self.assertIn("endpoint=ipc://", sim_a_env)
        self.assertIn("name=mem-0", sim_a_env)
        self.assertIn("queueEntryBytes=", sim_a_env)
        self.assertIn("queueEntries=", sim_a_env)
        self.assertIn("linkLatency=", sim_a_env)
        self.assertIn("syncInterval=", sim_a_env)

    def test_compile_with_custom_channel_params(self):
        """Test compilation with custom channel parameters in connections."""
        config_data = {
            "hosts": {"h1": {"ip": "127.0.0.1"}, "h2": {"ip": "127.0.0.2"}},
            "simulators": {
                "simA": {"host": "h1", "binary": "/bin/simA"},
                "simB": {"host": "h2", "binary": "/bin/simB"}
            },
            "connections": [["simA", 0, "simB", 0, {"link_latency": 200}]]
        }
        config_file = self._create_config_file(config_data, "custom_channel_config.json")

        compiler = ConfigCompiler(config_file)
        result = compiler.compile()

        self.assertEqual(len(result.simulator_instances), 2)

    def test_compile_accepts_camel_case_channel_aliases(self):
        """Test compilation with legacy camelCase channel parameter aliases."""
        config_data = {
            "global_defaults": {
                "queueEntryBytes": 512,
                "queueEntries": 32,
                "linkLatency": 400,
                "syncInterval": 100,
                "syncMode": "false",
            },
            "hosts": {"h1": {"ip": "127.0.0.1"}, "h2": {"ip": "127.0.0.2"}},
            "simulators": {
                "simA": {"host": "h1", "binary": "/bin/simA"},
                "simB": {"host": "h2", "binary": "/bin/simB"}
            },
            "connections": [["simA", 0, "simB", 0, {"linkLatency": 800}]]
        }
        config_file = self._create_config_file(config_data, "camel_case_channel_config.json")

        compiler = ConfigCompiler(config_file)
        result = compiler.compile()
        instances = {item.name: item for item in result.simulator_instances}
        sim_a_env = instances["simA"].env[constant.SIM_ENV_KEY]

        self.assertIn("queueEntryBytes=512", sim_a_env)
        self.assertIn("queueEntries=32", sim_a_env)
        self.assertIn("linkLatency=800", sim_a_env)
        self.assertIn("syncInterval=100", sim_a_env)
        self.assertIn("syncMode=false", sim_a_env)

    def test_compile_preserves_simulator_names(self):
        """Test that simulator names are preserved in output."""
        compiler = ConfigCompiler(self.sample_config_file)

        result = compiler.compile()

        sim_names = {item.name for item in result.simulator_instances}
        self.assertEqual(sim_names, {"simA", "simB"})

    def test_compile_with_args_field(self):
        """Test compilation with simulator args field."""
        config_data = {
            "hosts": {"h1": {"ip": "127.0.0.1"}},
            "simulators": {
                "simA": {
                    "host": "h1",
                    "binary": "/bin/sim",
                    "args": "--config conf.xml"
                }
            }
        }
        config_file = self._create_config_file(config_data, "args_config.json")

        compiler = ConfigCompiler(config_file)
        result = compiler.compile()

        sim_instance = result.simulator_instances[0]
        self.assertIsNotNone(sim_instance.binary_args)
        self.assertEqual(sim_instance.binary_args, ["--config", "conf.xml"])

    def test_compile_preserves_simulator_role(self):
        """Test compilation with optional simulator role field."""
        config_data = {
            "hosts": {"h1": {"ip": "127.0.0.1"}},
            "simulators": {
                "simA": {
                    "host": "h1",
                    "binary": "/bin/sim",
                    "role": "gem5"
                }
            }
        }
        config_file = self._create_config_file(config_data, "role_config.json")

        compiler = ConfigCompiler(config_file)
        result = compiler.compile()

        self.assertEqual(result.simulator_instances[0].role, "gem5")

    def test_compile_preserves_gm_gw_and_control_config(self):
        """Test compilation with GM/GW runtime control configuration."""
        config_data = {
            "hosts": {"h1": {"ip": ""}},
            "gm_gw": {
                "enabled": True,
                "gem5_quantum_ps": 1000,
                "network_control": {"endpoint": "tcp://127.0.0.1:34069"}
            },
            "simulators": {
                "gem5-0": {
                    "host": "h1",
                    "binary": "/bin/gem5",
                    "role": "gem5",
                    "control": {"time_scale_to_ps": 1}
                },
                "ns3ub-0": {
                    "host": "h1",
                    "binary": "/bin/ns3",
                    "role": "network",
                    "control": {"target": "ns3ub-0"}
                }
            },
            "connections": []
        }
        config_file = self._create_config_file(config_data, "gm_gw_config.json")

        compiler = ConfigCompiler(config_file)
        result = compiler.compile()
        instances = {item.name: item for item in result.simulator_instances}

        self.assertTrue(result.gm_gw["enabled"])
        self.assertEqual(result.gm_gw["gem5_quantum_ps"], 1000)
        self.assertEqual(instances["gem5-0"].control["time_scale_to_ps"], 1)
        self.assertEqual(instances["ns3ub-0"].control["target"], "ns3ub-0")
