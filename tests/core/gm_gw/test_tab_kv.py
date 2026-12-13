#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.

import unittest

from src.core.gm_gw.tab_kv import decode_message, encode_message


class TabKvCodecTest(unittest.TestCase):
    def test_encode_and_decode_round_trip(self):
        encoded = encode_message("CTRL_START_NET", {"ticks": 10, "mode": "once"})

        self.assertEqual(encoded, "CTRL_START_NET\tticks=10\tmode=once")
        self.assertEqual(
            decode_message(encoded),
            {"type": "CTRL_START_NET", "ticks": "10", "mode": "once"},
        )

    def test_decode_ignores_malformed_non_type_tokens(self):
        self.assertEqual(
            decode_message("CTRL_ACK\tbadtoken\tstate=PAUSED"),
            {"type": "CTRL_ACK", "state": "PAUSED"},
        )

    def test_encode_rejects_ambiguous_keys_or_values(self):
        with self.assertRaises(ValueError):
            encode_message("CTRL", {"bad=key": 1})
        with self.assertRaises(ValueError):
            encode_message("CTRL", {"key": "bad\tvalue"})


if __name__ == "__main__":
    unittest.main()
