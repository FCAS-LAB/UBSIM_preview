#!/usr/bin/env python3
"""Run an isolated collective benchmark on UBSIM OD."""

from __future__ import annotations

import argparse
import contextlib
import json
import os
import re
import subprocess
import sys
import time
import traceback
from datetime import datetime
from pathlib import Path


ROOT = Path(__file__).resolve().parent
# This pilot lives one level below the formal collectives directory; import
# the shared UBSIM runners from the benchmark root rather than the pilot dir.
PARENT = Path(
    os.environ.get("COLLECTIVE_RUNNER_ROOT", str(ROOT.parents[1]))
)
sys.path.insert(0, str(PARENT))

import run_ubsim_h2 as base  # noqa: E402
import run_ubsim_scale as common  # noqa: E402


BUILD_ROOT = Path(
    os.environ.get("COLLECTIVE_BUILD_ROOT", str(ROOT / "build_collective"))
)
SIGNAL_MODE = os.environ.get("COLLECTIVE_SIGNAL_MODE", "doorbell")
ROUNDS = 16


def mailbox_page_size(hosts: int) -> int:
    slots = ROUNDS * hosts
    return ROUNDS * 4096
RUN_TAG = os.environ.get(
    "COLLECTIVE_RUN_TAG", "record_ready" if SIGNAL_MODE == "record_ready" else ""
)


def phase_count(operation: str, hosts: int) -> int:
    if operation == "allreduce":
        return hosts.bit_length() - 1
    return hosts - 1


def main() -> None:
    if SIGNAL_MODE not in {"doorbell", "record_ready"}:
        raise RuntimeError(f"unsupported COLLECTIVE_SIGNAL_MODE: {SIGNAL_MODE}")
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--op", choices=("allgather", "allreduce", "alltoall"), required=True
    )
    parser.add_argument("--hosts", type=int, choices=(2, 4, 8), required=True)
    args = parser.parse_args()
    operation = args.op
    hosts = args.hosts
    binary_root = BUILD_ROOT / "ubsim" / operation
    for rank in range(hosts):
        binary = binary_root / f"h{hosts}_pair" / f"ubsim_rank{rank}"
        if not binary.is_file():
            raise RuntimeError("run build_collective_scale.sh before UBSIM")

    tag = f"_{RUN_TAG}" if RUN_TAG else ""
    root = (
        ROOT / "artifacts"
        / f"ubsim_{operation}_h{hosts}{tag}_{datetime.now():%Y%m%d_%H%M%S_%f}"
    )
    root.mkdir(parents=True)
    old_build_root = common.BUILD_ROOT
    old_page_size = common.PAGE_SIZE
    try:
        common.BUILD_ROOT = binary_root
        # Keep the runtime mapping identical to the compile-time mailbox
        # layout used by the round-expanded kernel.
        config_page_size = mailbox_page_size(hosts)
        common.PAGE_SIZE = config_page_size
        config = common.build_config(root, hosts)
        config_data = json.loads(config.read_text())
        route_page_arg = f"--ubsim-remote-route-page-size 0x{config_page_size:X}"
        for simulator in config_data["simulators"].values():
            args = simulator.get("args")
            if isinstance(args, str):
                simulator["args"] = args.replace(
                    route_page_arg, "--ubsim-remote-route-page-size 0x1000"
                )
        config.write_text(json.dumps(config_data, indent=2))
    finally:
        common.BUILD_ROOT = old_build_root
        common.PAGE_SIZE = old_page_size

    start = time.monotonic()
    # Run the Python orchestration in this pyzmq-enabled interpreter.  Keeping
    # pyzmq on sys.path (instead of PYTHONPATH) prevents the embedded Python
    # inside gem5 from accidentally importing Python 3.13 packages.
    with (root / "run.log").open("w") as log:
        old_cwd = Path.cwd()
        old_argv = list(sys.argv)
        try:
            os.chdir(base.RUNTIME)
            sys.argv = [str(base.RUNTIME / "simulate.py"), "-i", str(config)]
            sys.path.insert(0, str(base.RUNTIME))
            sys.path.insert(0, "/home/chenyk/anaconda3/lib/python3.13/site-packages")
            with contextlib.redirect_stdout(log), contextlib.redirect_stderr(log):
                import runpy
                runpy.run_path(str(base.RUNTIME / "simulate.py"), run_name="__main__")
            return_code = 0
        except SystemExit as exc:
            return_code = int(exc.code or 0)
        except BaseException:
            traceback.print_exc(file=log)
            return_code = 1
        finally:
            sys.argv = old_argv
            os.chdir(old_cwd)
    wall_s = time.monotonic() - start
    log_text = (root / "run.log").read_text(errors="replace")
    stdout = ""
    match = re.search(r"Log directory:\s+(\S+)", log_text)
    if match:
        for file in sorted(Path(match.group(1)).glob("gem5-*.stdout.log")):
            stdout += file.read_text(errors="replace")

    label = operation.upper()
    records = re.findall(
        rf"COLLECTIVE_{label} rank=(\d+) sent=(\d+) received=(\d+) "
        rf"doorbells_sent=(\d+) doorbells_received=(\d+) "
        rf"checksum=(\d+) expected=(\d+)",
        stdout,
    )
    phases = phase_count(operation, hosts) * ROUNDS
    expected_doorbells = 0 if SIGNAL_MODE == "record_ready" else phases
    valid = len(records) == hosts
    seen: set[int] = set()
    for rank_text, sent, received, db_sent, db_received, checksum, expected in records:
        rank = int(rank_text)
        seen.add(rank)
        valid = valid and int(sent) == phases and int(received) == phases
        valid = valid and int(db_sent) == expected_doorbells
        valid = valid and int(db_received) == expected_doorbells
        valid = valid and checksum == expected
    valid = valid and seen == set(range(hosts))

    summary = {
        "benchmark": operation,
        "framework": "UBSIM_OD",
        "hosts": hosts,
        "phases_per_rank": phases,
        "rounds": ROUNDS,
        "mailbox_page_bytes": 4096,
        "mailbox_total_bytes": hosts * hosts * ROUNDS * 4096,
        "logical_records": hosts * phases,
        "logical_doorbells": hosts * expected_doorbells,
        "signal_mode": SIGNAL_MODE,
        "wall_s": wall_s,
        "rc": return_code,
        "records": records,
        "valid": valid,
        "config": str(config),
        "artifact": str(root),
    }
    (root / "summary.json").write_text(json.dumps(summary, indent=2))
    print(json.dumps(summary, indent=2), flush=True)
    if return_code != 0 or not valid:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
