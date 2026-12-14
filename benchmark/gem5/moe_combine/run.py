#!/usr/bin/env python3
"""Run the MoE Combine benchmark."""

from __future__ import annotations

import os
import re
import sys
import time
from datetime import datetime
from pathlib import Path
from typing import Optional

# Allow running this entry point from any working directory.
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from common.runner import (
    BenchmarkEnvironment, finish, launch, parse_hosts, read_guest_stdout,
)
from common.scale import moe_experts, moe_tokens

ENV = BenchmarkEnvironment(__file__, "MOE_COMBINE_BUILD_ROOT")
WORK = ENV.work


def expected_transfer_count(
    source: int,
    destination: int,
    hosts: int,
    tokens: Optional[int] = None,
    experts: Optional[int] = None,
) -> int:
    tokens = moe_tokens(hosts) if tokens is None else tokens
    experts = moe_experts(hosts) if experts is None else experts
    count = 0
    begin = tokens * source // hosts
    end = tokens * (source + 1) // hosts
    for token in range(begin, end):
        for route in range(2):
            owner = (token * 3 + route + 1) % experts % hosts
            if owner == destination:
                count += 1
    return count


def dispatch_transfer_count(source: int, destination: int, hosts: int) -> int:
    return expected_transfer_count(source, destination, hosts)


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
    hosts = parse_hosts()
    record_ready_signal = os.environ.get("MOE_SIGNAL_MODE", "").strip().lower() == "record_ready"
    ENV.require_binaries(hosts, "run moe_combine/build.sh before launching UBSIM")

    root = WORK / "artifacts" / f"ubsim_combine_h{hosts}_{datetime.now():%Y%m%d_%H%M%S_%f}"
    root.mkdir(parents=True)
    config = ENV.build_config(root, hosts)

    start = time.monotonic()
    process = launch(ENV.runtime, root, config)
    stdout = read_guest_stdout(root)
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
    finish(root, summary)


if __name__ == "__main__":
    main()
