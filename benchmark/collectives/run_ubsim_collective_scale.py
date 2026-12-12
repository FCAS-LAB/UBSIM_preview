#!/usr/bin/env python3
"""Run an isolated collective benchmark on native UBSIM TQ."""

from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
import time
from datetime import datetime
from pathlib import Path


ROOT = Path(__file__).resolve().parent
PARENT = ROOT.parent
sys.path.insert(0, str(PARENT))

import run_ubsim_h2 as base  # noqa: E402
import run_ubsim_scale as common  # noqa: E402
from scale_config import collective_page_size, phase_count, validate_hosts  # noqa: E402


BUILD_ROOT = Path(
    os.environ.get("COLLECTIVE_BUILD_ROOT", str(ROOT / "build_collective"))
)
SIGNAL_MODE = os.environ.get("COLLECTIVE_SIGNAL_MODE", "doorbell")
RUN_TAG = os.environ.get(
    "COLLECTIVE_RUN_TAG", "record_ready" if SIGNAL_MODE == "record_ready" else ""
)


def main() -> None:
    if SIGNAL_MODE not in {"doorbell", "record_ready"}:
        raise RuntimeError(f"unsupported COLLECTIVE_SIGNAL_MODE: {SIGNAL_MODE}")
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--op", choices=("allgather", "allreduce", "alltoall"), required=True
    )
    parser.add_argument("--hosts", type=int, required=True)
    args = parser.parse_args()
    operation = args.op
    hosts = validate_hosts(args.hosts)
    override_text = os.environ.get("COLLECTIVE_MAILBOX_PAGE_SIZE")
    override = int(override_text, 0) if override_text else None
    page_size = collective_page_size(hosts, override)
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
    try:
        common.BUILD_ROOT = binary_root
        config = common.build_config(root, hosts, page_size=page_size)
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
    phases = phase_count(operation, hosts)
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
        "framework": "UBSIM_TQ",
        "hosts": hosts,
        "phases_per_rank": phases,
        "logical_records": hosts * phases,
        "logical_doorbells": hosts * expected_doorbells,
        "signal_mode": SIGNAL_MODE,
        "mailbox_page_size": page_size,
        "wall_s": wall_s,
        "rc": process.returncode,
        "records": records,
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
