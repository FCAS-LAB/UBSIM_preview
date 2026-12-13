#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.

"""Tests for ConfigValidator - configuration validation rules."""

import unittest

from src.core.config_manager.config_validator import ConfigValidator
from src.core.utils.constant import constant


class TestConfigValidator(unittest.TestCase):
    """Test suite for ConfigValidator class."""

    def setUp(self):
        """Create a ConfigValidator instance for testing."""
        self.validator = ConfigValidator()

    def test_validate_valid_config(self):
        """Test validation of a complete valid configuration."""
        config = {
            "hosts": {
                "h1": {"ip": "192.168.1.10"},
                "h2": {"ip": "192.168.1.11"}
            },
            "simulators": {
                "simA": {
                    "host": "h1",
                    "binary": "/bin/simA",
                    "env": {"DEBUG": "1"}
                },
                "simB": {
                    "host": "h2",
                    "binary": "/bin/simB"
                }
            },
            "connections": [["simA", 0, "simB", 8]],
            "global_defaults": {
                "queue_entry_bytes": 2048,
                "queue_entries": 8192
            }
        }

        self.validator.validate(config)
        # If we reach here, validation passed

    def test_validate_empty_config(self):
        """Test validation passes for minimal empty config."""
        config = {"hosts": {}, "simulators": {}}
        self.validator.validate(config)
        # If we reach here, validation passed

    def test_validate_ipv4_address(self):
        """Test validation of valid IPv4 addresses."""
        config = {
            "hosts": {
                "h1": {"ip": "192.168.1.1"},
                "h2": {"ip": "10.0.0.1"},
                "h3": {"ip": "172.16.0.1"}
            },
            "simulators": {
                "simA": {"host": "h1"},
                "simB": {"host": "h2"},
                "simC": {"host": "h3"}
            }
        }

        self.validator.validate(config)
        # If we reach here, validation passed

    def test_validate_ipv6_address(self):
        """Test validation of valid IPv6 addresses."""
        config = {
            "hosts": {
                "h1": {"ip": "2001:db8::1"},
                "h2": {"ip": "fe80::1"}
            },
            "simulators": {
                "simA": {"host": "h1"},
                "simB": {"host": "h2"}
            }
        }

        self.validator.validate(config)
        # If we reach here, validation passed

    def test_validate_invalid_ip_address(self):
        """Test that invalid IP address raises ValueError."""
        config = {
            "hosts": {
                "h1": {"ip": "999.999.999.999"}
            },
            "simulators": {
                "simA": {"host": "h1"}
            }
        }

        with self.assertRaises(ValueError) as context:
            self.validator.validate(config)

        self.assertIn("Invalid IP address format", str(context.exception))
        self.assertIn("h1", str(context.exception))

    def test_validate_missing_host_field_in_simulator(self):
        """Test that missing host field in simulator raises ValueError."""
        config = {
            "hosts": {"h1": {"ip": "192.168.1.1"}},
            "simulators": {
                "simA": {"binary": "/bin/simA"}
            }
        }

        with self.assertRaises(ValueError) as context:
            self.validator.validate(config)

        self.assertIn("missing 'host' field", str(context.exception))
        self.assertIn("simA", str(context.exception))

    def test_validate_undefined_host_reference(self):
        """Test that reference to undefined host raises ValueError."""
        config = {
            "hosts": {"h1": {"ip": "192.168.1.1"}},
            "simulators": {
                "simA": {"host": "h2"}
            }
        }

        with self.assertRaises(ValueError) as context:
            self.validator.validate(config)

        self.assertIn("refers to undefined host alias", str(context.exception))
        self.assertIn("h2", str(context.exception))

    def test_validate_empty_ip_allowed(self):
        """Test that empty IP address (local host) is allowed."""
        config = {
            "hosts": {
                "h1": {"ip": ""},
                "h2": {"ip": "192.168.1.1"}
            },
            "simulators": {
                "simA": {"host": "h1"},
                "simB": {"host": "h2"}
            }
        }

        self.validator.validate(config)
        # If we reach here, validation passed

    def test_validate_env_vars_valid(self):
        """Test validation of valid environment variable configuration."""
        config = {
            "hosts": {"h1": {"ip": "192.168.1.1"}},
            "simulators": {
                "simA": {
                    "host": "h1",
                    "env": {
                        "DEBUG_LEVEL": "3",
                        "PATH": "/usr/bin",
                        "HOME": "/home/user"
                    }
                }
            }
        }

        self.validator.validate(config)
        # If we reach here, validation passed

    def test_validate_env_vars_empty_key(self):
        """Test that empty env key raises ValueError."""
        config = {
            "hosts": {"h1": {"ip": "192.168.1.1"}},
            "simulators": {
                "simA": {
                    "host": "h1",
                    "env": {"": "value"}
                }
            }
        }

        with self.assertRaises(ValueError) as context:
            self.validator.validate(config)

        self.assertIn("Invalid or empty env key", str(context.exception))

    def test_validate_env_var_key_with_colon(self):
        """Test that env key with colon raises ValueError."""
        config = {
            "hosts": {"h1": {"ip": "192.168.1.1"}},
            "simulators": {
                "simA": {
                    "host": "h1",
                    "env": {"key:value": "data"}
                }
            }
        }

        with self.assertRaises(ValueError) as context:
            self.validator.validate(config)

        self.assertIn("contains illegal ':'", str(context.exception))

    def test_validate_reserved_env_key(self):
        """Test that reserved SIM_ENV_KEY raises ValueError."""
        config = {
            "hosts": {"h1": {"ip": "192.168.1.1"}},
            "simulators": {
                "simA": {
                    "host": "h1",
                    "env": {constant.SIM_ENV_KEY: "custom_value"}
                }
            }
        }

        with self.assertRaises(ValueError) as context:
            self.validator.validate(config)

        self.assertIn("is reserved", str(context.exception))
        self.assertIn(constant.SIM_ENV_KEY, str(context.exception))

    def test_validate_env_var_empty_value(self):
        """Test that empty env value raises ValueError."""
        config = {
            "hosts": {"h1": {"ip": "192.168.1.1"}},
            "simulators": {
                "simA": {
                    "host": "h1",
                    "env": {"KEY": ""}
                }
            }
        }

        with self.assertRaises(ValueError) as context:
            self.validator.validate(config)

        self.assertIn("has an empty value", str(context.exception))

    def test_validate_env_var_none_value(self):
        """Test that None env value raises ValueError."""
        config = {
            "hosts": {"h1": {"ip": "192.168.1.1"}},
            "simulators": {
                "simA": {
                    "host": "h1",
                    "env": {"KEY": None}
                }
            }
        }

        with self.assertRaises(ValueError) as context:
            self.validator.validate(config)

        self.assertIn("has an empty value", str(context.exception))

    def test_validate_env_var_type_conversion(self):
        """Test that env values are converted to strings."""
        config = {
            "hosts": {"h1": {"ip": "192.168.1.1"}},
            "simulators": {
                "simA": {
                    "host": "h1",
                    "env": {
                        "NUM": 123,
                        "FLOAT": 3.14,
                        "BOOL": True
                    }
                }
            }
        }

        self.validator.validate(config)

        self.assertEqual(config["simulators"]["simA"]["env"]["NUM"], "123")
        self.assertEqual(config["simulators"]["simA"]["env"]["FLOAT"], "3.14")
        self.assertEqual(config["simulators"]["simA"]["env"]["BOOL"], "True")

    def test_validate_topology_valid_connection(self):
        """Test validation of valid topology connection."""
        config = {
            "hosts": {"h1": {"ip": "192.168.1.1"}},
            "simulators": {
                "simA": {"host": "h1"},
                "simB": {"host": "h1"}
            },
            "connections": [
                ["simA", 0, "simB", 8]
            ]
        }

        self.validator.validate(config)
        # If we reach here, validation passed

    def test_validate_topology_with_multiple_connections(self):
        """Test validation of multiple topology connections."""
        config = {
            "hosts": {"h1": {"ip": "192.168.1.1"}},
            "simulators": {
                "simA": {"host": "h1"},
                "simB": {"host": "h1"},
                "simC": {"host": "h1"}
            },
            "connections": [
                ["simA", 0, "simB", 8],
                ["simA", 1, "simC", 0],
                ["simB", 16, "simC", 16]
            ]
        }

        self.validator.validate(config)
        # If we reach here, validation passed

    def test_validate_topology_incomplete_connection(self):
        """Test that incomplete connection is skipped with warning."""
        config = {
            "hosts": {"h1": {"ip": "192.168.1.1"}},
            "simulators": {
                "simA": {"host": "h1"},
                "simB": {"host": "h1"}
            },
            "connections": [
                ["simA", 0, "simB"]
            ]
        }

        self.validator.validate(config)
        # If we reach here, validation passed (incomplete connection is skipped with warning)

    def test_validate_topology_unknown_simulator(self):
        """Test that reference to unknown simulator raises ValueError."""
        config = {
            "hosts": {"h1": {"ip": "192.168.1.1"}},
            "simulators": {
                "simA": {"host": "h1"}
            },
            "connections": [
                ["simA", 0, "unknown_sim", 8]
            ]
        }

        with self.assertRaises(ValueError) as context:
            self.validator.validate(config)

        self.assertIn("unknown simulator", str(context.exception))
        self.assertIn("unknown_sim", str(context.exception))

    def test_validate_topology_negative_port(self):
        """Test that negative port number raises ValueError."""
        config = {
            "hosts": {"h1": {"ip": "192.168.1.1"}},
            "simulators": {
                "simA": {"host": "h1"},
                "simB": {"host": "h1"}
            },
            "connections": [
                ["simA", -1, "simB", 8]
            ]
        }

        with self.assertRaises(ValueError) as context:
            self.validator.validate(config)

        self.assertIn("must be a non-negative integer", str(context.exception))
        self.assertIn("Port A", str(context.exception))

    def test_validate_topology_string_port(self):
        """Test that string port number raises ValueError."""
        config = {
            "hosts": {"h1": {"ip": "192.168.1.1"}},
            "simulators": {
                "simA": {"host": "h1"},
                "simB": {"host": "h1"}
            },
            "connections": [
                ["simA", "not_a_number", "simB", 8]
            ]
        }

        with self.assertRaises(ValueError) as context:
            self.validator.validate(config)

        self.assertIn("must be a non-negative integer", str(context.exception))

    def test_validate_topology_self_loop(self):
        """Test that self-loop connection raises ValueError."""
        config = {
            "hosts": {"h1": {"ip": "192.168.1.1"}},
            "simulators": {
                "simA": {"host": "h1"}
            },
            "connections": [
                ["simA", 0, "simA", 8]
            ]
        }

        with self.assertRaises(ValueError) as context:
            self.validator.validate(config)

        self.assertIn("Self-loop detected", str(context.exception))
        self.assertIn("simA", str(context.exception))

    def test_validate_global_params_valid_numbers(self):
        """Test validation of valid global parameter values."""
        config = {
            "hosts": {"h1": {"ip": "192.168.1.1"}},
            "simulators": {
                "simA": {"host": "h1"}
            },
            "global_defaults": {
                "queue_entry_bytes": 2048,
                "queue_entries": 8192,
                "link_latency": 100000,
                "sync_interval": 50000
            }
        }

        self.validator.validate(config)
        # If we reach here, validation passed

    def test_validate_global_params_negative_number(self):
        """Test that negative global param raises ValueError."""
        config = {
            "hosts": {"h1": {"ip": "192.168.1.1"}},
            "simulators": {
                "simA": {"host": "h1"}
            },
            "global_defaults": {
                "queue_entry_bytes": -100
            }
        }

        with self.assertRaises(ValueError) as context:
            self.validator.validate(config)

        self.assertIn("must be a positive number", str(context.exception))
        self.assertIn("queue_entry_bytes", str(context.exception))

    def test_validate_global_params_non_numeric(self):
        """Test that non-numeric global param raises ValueError."""
        config = {
            "hosts": {"h1": {"ip": "192.168.1.1"}},
            "simulators": {
                "simA": {"host": "h1"}
            },
            "global_defaults": {
                "queue_entry_bytes": "not_a_number"
            }
        }

        with self.assertRaises(ValueError) as context:
            self.validator.validate(config)

        self.assertIn("must be a positive number", str(context.exception))

    def test_validate_global_params_float_values(self):
        """Test that float values for global params are valid."""
        config = {
            "hosts": {"h1": {"ip": "192.168.1.1"}},
            "simulators": {
                "simA": {"host": "h1"}
            },
            "global_defaults": {
                "link_latency": 100.5,
                "sync_interval": 50.75
            }
        }

        self.validator.validate(config)
        # If we reach here, validation passed

    def test_validate_global_params_zero_value(self):
        """Test that zero value for global param is invalid."""
        config = {
            "hosts": {"h1": {"ip": "192.168.1.1"}},
            "simulators": {
                "simA": {"host": "h1"}
            },
            "global_defaults": {
                "queue_entry_bytes": 0
            }
        }

        with self.assertRaises(ValueError) as context:
            self.validator.validate(config)

        self.assertIn("must be a positive number", str(context.exception))

    def test_validate_env_vars_not_dict_type(self):
        """Test that non-dict env field raises error when not None."""
        config = {
            "hosts": {"h1": {"ip": "192.168.1.1"}},
            "simulators": {
                "simA": {
                    "host": "h1",
                    "env": "not_a_dict"
                }
            }
        }

        with self.assertRaises(ValueError) as context:
            self.validator.validate(config)

        self.assertIn("must be a dict", str(context.exception))
        self.assertIn("env", str(context.exception))