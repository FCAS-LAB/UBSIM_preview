#!/usr/bin/env python3
"""Run reverse-route MoE Combine on native UBSIM TQ for a power-of-two host count."""

from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import time
from datetime import datetime
from pathlib import Path

import run_ubsim_h2 as base
import run_ubsim_scale as common


WORK = Path(__file__).resolve().parent
BUILD_ROOT = Path(os.environ.get("MOE_COMBINE_BUILD_ROOT", str(WORK / "build_combine")))


def dispatch_transfer_count(source: int, destination: int, hosts: int) -> int:
    return common.expected_transfer_count(source, destination, hosts)


def combine_transfer_count(source: int, destination: int, hosts: int) -> int:
    return dispatch_transfer_count(destination, source, hosts)


def expected_counts(rank: int, hosts: int) -> tuple[int, int]:
    sent = sum(
        combine_transfer_count(rank, destination, hosts)
        for destination in range(hosts) if destination != rank
    )
    received = sum(
        combine_transfer_count(source, rank, hosts)
        for source in range(hosts) if source != rank
    )
    return sent, received


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--hosts", type=int, required=True)
    args = parser.parse_args()
    hosts = common.validate_hosts(args.hosts)
    record_ready_signal = os.environ.get("MOE_SIGNAL_MODE", "").strip().lower() == "record_ready"
    for rank in range(hosts):
        binary = BUILD_ROOT / f"h{hosts}_pair" / f"ubsim_rank{rank}"
        if not binary.is_file():
            raise RuntimeError("run build_combine_scale.sh before launching UBSIM")

    root = WORK / "artifacts" / f"ubsim_combine_h{hosts}_{datetime.now():%Y%m%d_%H%M%S_%f}"
    root.mkdir(parents=True)
    old_build_root = common.BUILD_ROOT
    try:
        common.BUILD_ROOT = BUILD_ROOT
        config = common.build_config(root, hosts)
    finally:
        common.BUILD_ROOT = old_build_root

    start = time.monotonic()
    with (root / "run.log").open("w") as log:
        process = subprocess.run(
            ["python3", str(base.RUNTIME / "simulate.py"), "-i", str(config)],
            cwd=base.RUNTIME,
            stdout=log,
            stderr=subprocess.STDOUT,
            env=base.runtime_env(),
            timeout=900,
        )
    log_text = (root / "run.log").read_text(errors="replace")
    stdout = ""
    match = re.search(r"Log directory:\s+(\S+)", log_text)
    if match:
        for file in sorted(Path(match.group(1)).glob("gem5-*.stdout.log")):
            stdout += file.read_text(errors="replace")
    records = re.findall(
        r"MOE_COMBINE rank=(\d+) sent=(\d+) received=(\d+) "
        r"doorbells_sent=(\d+) doorbells_received=(\d+) "
        r"checksum=(\d+) expected=(\d+)",
        stdout,
    )
    profile_records = re.findall(
        r"MOE_COMBINE rank=(\d+).*?profile_waits=(\d+) "
        r"profile_doorbell_reads=(\d+) profile_record_reads=(\d+)",
        stdout,
    )
    valid = len(records) == hosts
    for rank_text, sent_text, received_text, db_sent, db_received, checksum, expected in records:
        rank = int(rank_text)
        valid = valid and (int(sent_text), int(received_text)) == expected_counts(rank, hosts)
        active_sent = sum(
            1 for destination in range(hosts)
            if destination != rank and combine_transfer_count(rank, destination, hosts) > 0
        )
        active_received = sum(
            1 for source in range(hosts)
            if source != rank and combine_transfer_count(source, rank, hosts) > 0
        )
        expected_doorbells_sent = 0 if record_ready_signal else active_sent
        expected_doorbells_received = 0 if record_ready_signal else active_received
        valid = valid and int(db_sent) == expected_doorbells_sent
        valid = valid and int(db_received) == expected_doorbells_received
        valid = valid and checksum == expected
    summary = {
        "benchmark": "moe_combine",
        "hosts": hosts,
        "wall_s": time.monotonic() - start,
        "rc": process.returncode,
        "records": records,
        "profile": profile_records,
        "valid": valid,
        "config": str(config),
        "artifact": str(root),
    }
    (root / "summary.json").write_text(json.dumps(summary, indent=2))
    print(json.dumps(summary, indent=2), flush=True)
    if process.returncode != 0 or not valid:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
