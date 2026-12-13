#!/usr/bin/env python
# -*- coding: utf-8 -*-
# Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
import argparse
import os
from src.core.utils.logger import setup_logging
from src.core.utils.cli import welcome_message, get_user_input_path
from src.core.utils.constant import constant
from src.core.workflows.simulate import run_simulate

if __name__ == "__main__":
    setup_logging(log_to_file=True)
    
    parser = argparse.ArgumentParser(description="UBSIM Simulator")
    parser.add_argument("-i", "--input", help="Path to input topology.json", default=None)
    args = parser.parse_args()
    
    if args.input is None:
        welcome_message()
        default_topo = constant.BASE_DIR / "example" / "topology.json"
        if not os.path.exists(default_topo):
            default_topo = "topology.json"
        input_path = get_user_input_path(default_topo)
    else:
        input_path = args.input
    
    run_simulate(input_path)