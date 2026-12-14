#!/usr/bin/env python3
"""Run the allreduce benchmark on native UBSIM TQ."""

from __future__ import annotations

import os
import re
import sys
import time
from datetime import datetime
from pathlib import Path

# Allow running this entry point from any working directory.
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from common.runner import (
    BenchmarkEnvironment, finish, launch, parse_hosts, read_guest_stdout,
)
from common.scale import collective_page_size, validate_hosts

ENV = BenchmarkEnvironment(__file__, "COLLECTIVE_BUILD_ROOT", binary_subdir="ubsim/allreduce")
ROOT = ENV.work
SIGNAL_MODE = os.environ.get("COLLECTIVE_SIGNAL_MODE", "doorbell")
RUN_TAG = os.environ.get("COLLECTIVE_RUN_TAG", "record_ready" if SIGNAL_MODE == "record_ready" else "")


def phase_count(hosts: int) -> int:
    validate_hosts(hosts)
    return hosts.bit_length() - 1


def main() -> None:
    if SIGNAL_MODE not in {"doorbell", "record_ready"}:
        raise RuntimeError(f"unsupported COLLECTIVE_SIGNAL_MODE: {SIGNAL_MODE}")
    hosts = parse_hosts()
    operation = "allreduce"
    override_text = os.environ.get("COLLECTIVE_MAILBOX_PAGE_SIZE")
    override = int(override_text, 0) if override_text else None
    page_size = collective_page_size(hosts, override)
    ENV.require_binaries(hosts, "run all_reduce/build.sh before UBSIM")

    tag = f"_{RUN_TAG}" if RUN_TAG else ""
    root = (
        ROOT / "artifacts"
        / f"ubsim_{operation}_h{hosts}{tag}_{datetime.now():%Y%m%d_%H%M%S_%f}"
    )
    root.mkdir(parents=True)
    config = ENV.build_config(root, hosts, page_size=page_size)

    start = time.monotonic()
    process = launch(ENV.runtime, root, config)
    wall_s = time.monotonic() - start
    stdout = read_guest_stdout(root)
    label = operation.upper()
    records = re.findall(
        rf"COLLECTIVE_{label} rank=(\d+) sent=(\d+) received=(\d+) "
        rf"doorbells_sent=(\d+) doorbells_received=(\d+) "
        rf"checksum=(\d+) expected=(\d+)",
        stdout,
    )
    phases = phase_count(hosts)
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
    finish(root, summary)


if __name__ == "__main__":
    main()
