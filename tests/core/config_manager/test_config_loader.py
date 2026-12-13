#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.

"""Tests for ConfigFileLoader - configuration file loading functionality."""

import json
import tempfile
import unittest
from pathlib import Path

from src.core.config_manager.config_loader import ConfigFileLoader


class TestConfigFileLoader(unittest.TestCase):
    """Test suite for ConfigFileLoader class."""

    def setUp(self):
        """Create temporary directory for testing."""
        self._temp_dir = tempfile.TemporaryDirectory()
        self.addCleanup(self._temp_dir.cleanup)

    def _create_config_file(self, config_data):
        """Create a temporary JSON config file for testing."""
        config_file = Path(self._temp_dir.name) / "test_config.json"
        with open(config_file, "w", encoding="utf-8") as f:
            json.dump(config_data, f)
        return str(config_file)

    def test_load_valid_config(self):
        """Test loading a valid configuration file."""
        config_data = {
            "hosts": {"h1": {"ip": "192.168.1.1"}},
            "simulators": {"simA": {"host": "h1", "binary": "/bin/sim"}}
        }
        config_path = self._create_config_file(config_data)
        loader = ConfigFileLoader(config_path)

        result = loader.load()

        self.assertEqual(result, config_data)
        self.assertEqual(loader.config_path, config_path)

    def test_valid_config_with_defaults(self):
        """Test loading config with default values and empty sections."""
        config_data = {
            "global_defaults": {"queue_entry_bytes": 2048},
            "hosts": {},
            "simulators": {},
            "connections": []
        }
        config_path = self._create_config_file(config_data)
        loader = ConfigFileLoader(config_path)

        result = loader.load()

        self.assertEqual(result["global_defaults"]["queue_entry_bytes"], 2048)
        self.assertEqual(result["hosts"], {})
        self.assertEqual(result["simulators"], {})
        self.assertEqual(result["connections"], [])

    def test_file_not_found(self):
        """Test that FileNotFoundError is raised when config file doesn't exist."""
        non_existent_path = "/tmp/non_existent_config_12345.json"
        loader = ConfigFileLoader(non_existent_path)

        with self.assertRaises(FileNotFoundError) as context:
            loader.load()

        self.assertIn("Configuration file not found", str(context.exception))

    def test_json_decode_error(self):
        """Test that JSONDecodeError is raised for invalid JSON."""
        config_file = Path(self._temp_dir.name) / "invalid.json"
        with open(config_file, "w", encoding="utf-8") as f:
            f.write("{ invalid json content }")

        loader = ConfigFileLoader(str(config_file))

        with self.assertRaises(json.JSONDecodeError) as context:
            loader.load()

        self.assertIn("Failed to parse JSON configuration file", str(context.exception))

    def test_empty_config_file(self):
        """Test loading an empty JSON object."""
        config_data = {}
        config_path = self._create_config_file(config_data)
        loader = ConfigFileLoader(config_path)

        result = loader.load()

        self.assertEqual(result, {})

    def test_config_file_unicode_content(self):
        """Test loading config file with unicode content."""
        config_data = {
            "hosts": {
                "中国主机": {"ip": "192.168.1.1"},
                "日本主机": {"ip": "192.168.1.2"}
            }
        }
        config_path = self._create_config_file(config_data)
        loader = ConfigFileLoader(config_path)

        result = loader.load()

        self.assertIn("中国主机", result["hosts"])
        self.assertIn("日本主机", result["hosts"])

    def test_config_file_with_arrays(self):
        """Test loading config file with array structures."""
        config_data = {
            "connections": [
                ["simA", 0, "simB", 8],
                ["simA", 1, "simC", 0]
            ]
        }
        config_path = self._create_config_file(config_data)
        loader = ConfigFileLoader(config_path)

        result = loader.load()

        self.assertEqual(len(result["connections"]), 2)
        self.assertEqual(result["connections"][0], ["simA", 0, "simB", 8])

    def test_config_file_with_nested_objects(self):
        """Test loading config file with nested object structures."""
        config_data = {
            "simulators": {
                "simA": {
                    "host": "h1",
                    "binary": "/bin/sim",
                    "env": {
                        "VAR1": "value1",
                        "VAR2": "value2"
                    }
                }
            }
        }
        config_path = self._create_config_file(config_data)
        loader = ConfigFileLoader(config_path)

        result = loader.load()

        self.assertEqual(result["simulators"]["simA"]["env"]["VAR1"], "value1")
        self.assertEqual(result["simulators"]["simA"]["env"]["VAR2"], "value2")

    def test_config_file_numeric_values(self):
        """Test loading config file with various numeric types."""
        config_data = {
            "global_defaults": {
                "queue_entries": 8192,
                "queue_entry_bytes": 2048.5,
                "link_latency": 100000,
                "sync_interval": 50000
            }
        }
        config_path = self._create_config_file(config_data)
        loader = ConfigFileLoader(config_path)

        result = loader.load()

        self.assertEqual(result["global_defaults"]["queue_entries"], 8192)
        self.assertEqual(result["global_defaults"]["queue_entry_bytes"], 2048.5)
        self.assertEqual(result["global_defaults"]["link_latency"], 100000)

    def test_config_file_boolean_values(self):
        """Test loading config file with boolean values."""
        config_data = {
            "simulators": {
                "simA": {
                    "host": "h1",
                    "is_master": True,
                    "log_to_console": False
                }
            }
        }
        config_path = self._create_config_file(config_data)
        loader = ConfigFileLoader(config_path)

        result = loader.load()

        self.assertIs(result["simulators"]["simA"]["is_master"], True)
        self.assertIs(result["simulators"]["simA"]["log_to_console"], False)
