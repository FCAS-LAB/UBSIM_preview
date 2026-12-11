#!/usr/bin/env python3
"""Collect repeated UBSIM collective samples.

This is an orchestration-only runner.  It does not rebuild or modify either
simulator, the shared collective kernel, or either transport frontend.
"""

from __future__ import annotations

import argparse
import csv
import json
import os
import re
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path


ROOT = Path(__file__).resolve().parent
BENCHMARK_ROOT = ROOT.parent
UBSIM_BASELINE = Path("/home/chenyk/UBSIM-clean")
UBSIM_RUNTIME = Path("/home/chenyk/benchmark_migration/aligned_compare/ubsim_runtime")
ISOLATED_ROOT = Path(
    "/home/chenyk/benchmark_migration/moe_dispatch_doorbell_h2_20260828"
)
IMAGE = "codex-aligned-build:20260827"
UBSIM_GEM5_BINARY = Path(
    os.environ.get("UBSIM_GEM5_BINARY", str(ISOLATED_ROOT / "gem5/build/X86/gem5.opt"))
)
UBSIM_GEM5_CONFIG = Path(
    os.environ.get("UBSIM_GEM5_CONFIG", str(ISOLATED_ROOT / "gem5/run_ubsim_se.py"))
)
UBSIM_NS3_BINARY = Path(
    os.environ.get(
        "UBSIM_NS3_BINARY",
        str(
            ISOLATED_ROOT
            / "ns-3-ub/build/scratch/ns3.44-ub-ubsim-host-default"
        ),
    )
)
COLLECTIVE_BUILD_ROOT = Path(
    os.environ.get("COLLECTIVE_BUILD_ROOT", str(ROOT / "build_collective"))
)
COLLECTIVE_RUN_TAG = os.environ.get("COLLECTIVE_RUN_TAG", "")

FIELDS = [
    "timestamp_utc",
    "operation",
    "framework",
    "hosts",
    "repetition",
    "wall_s",
    "return_code",
    "valid",
    "records",
    "doorbells",
    "flushes",
    "expected_flushes",
    "load1_before",
    "load1_after",
    "artifact",
    "command_log",
]


def utc_now() -> str:
    return datetime.now(timezone.utc).isoformat(timespec="seconds")


def parse_json_output(text: str) -> dict[str, object]:
    start = text.find("{")
    if start < 0:
        raise ValueError("UBSIM output did not contain JSON")
    value, _ = json.JSONDecoder().raw_decode(text[start:])
    if not isinstance(value, dict):
        raise ValueError("UBSIM JSON output was not an object")
    return value


def run_ubsim(operation: str, hosts: int, repetition: int, log: Path) -> dict[str, object]:
    container = f"collective-stability-{os.getpid()}-{operation}-h{hosts}-r{repetition}"
    command = [
        "docker",
        "run",
        "--rm",
        "--name",
        container,
        "--network",
        "host",
        "--ipc",
        "host",
        "-v",
        "/home/chenyk/benchmark_migration:/home/chenyk/benchmark_migration",
        "-v",
        "/home/chenyk/UBSIM-clean:/home/chenyk/UBSIM-clean:ro",
        "-w",
        str(ROOT),
        "-e",
        f"UBSIM_BASELINE={UBSIM_BASELINE}",
        "-e",
        f"UBSIM_RUNTIME={UBSIM_RUNTIME}",
        "-e",
        f"UBSIM_GEM5_BINARY={UBSIM_GEM5_BINARY}",
        "-e",
        f"UBSIM_GEM5_CONFIG={UBSIM_GEM5_CONFIG}",
        "-e",
        f"UBSIM_NS3_BINARY={UBSIM_NS3_BINARY}",
        "-e",
        f"COLLECTIVE_BUILD_ROOT={COLLECTIVE_BUILD_ROOT}",
        "-e",
        f"COLLECTIVE_RUN_TAG={COLLECTIVE_RUN_TAG}",
        IMAGE,
        "python3",
        "run_ubsim_collective_scale.py",
        "--op",
        operation,
        "--hosts",
        str(hosts),
    ]
    try:
        process = subprocess.run(
            command,
            text=True,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            timeout=1200,
        )
    except subprocess.TimeoutExpired as error:
        subprocess.run(
            ["docker", "rm", "-f", container],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            check=False,
        )
        text = error.stdout or ""
        if isinstance(text, bytes):
            text = text.decode(errors="replace")
        log.write_text(text + "TIMEOUT", errors="replace")
        return {
            "wall_s": "",
            "return_code": 124,
            "valid": False,
            "records": "",
            "doorbells": "",
            "flushes": "",
            "expected_flushes": "",
            "artifact": "",
        }

    log.write_text(process.stdout, errors="replace")
    try:
        summary = parse_json_output(process.stdout)
    except (ValueError, json.JSONDecodeError):
        summary = {}
    return {
        "wall_s": summary.get("wall_s", ""),
        "return_code": process.returncode,
        "valid": bool(summary.get("valid", False)) and process.returncode == 0,
        "records": summary.get("logical_records", ""),
        "doorbells": summary.get("logical_doorbells", ""),
        "flushes": "",
        "expected_flushes": "",
        "artifact": summary.get("artifact", ""),
    }



def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--repetitions", type=int, default=5)
    parser.add_argument(
        "--operations",
        nargs="+",
        choices=("allgather", "allreduce", "alltoall"),
        default=("allgather", "allreduce", "alltoall"),
    )
    parser.add_argument(
        "--hosts", nargs="+", type=int, default=(2, 4, 8, 16, 32, 64, 128)
    )
    parser.add_argument(
        "--frameworks",
        nargs="+",
        choices=("UBSIM_OD",),
        default=("UBSIM_OD",),
    )
    parser.add_argument(
        "--output-dir",
        type=Path,
        default=ROOT / "stability_runs" / f"collectives_{datetime.now():%Y%m%d_%H%M%S}",
    )
    args = parser.parse_args()
    if args.repetitions < 1:
        parser.error("--repetitions must be positive")

    output = args.output_dir.resolve()
    output.mkdir(parents=True, exist_ok=False)
    raw_csv = output / "raw_samples.csv"
    manifest = {
        "created_utc": utc_now(),
        "repetitions": args.repetitions,
        "operations": args.operations,
        "hosts": args.hosts,
        "frameworks": args.frameworks,
        "ubsim_image": IMAGE,
        "ubsim_gem5_binary": str(UBSIM_GEM5_BINARY),
        "ubsim_gem5_config": str(UBSIM_GEM5_CONFIG),
        "ubsim_ns3_binary": str(UBSIM_NS3_BINARY),
        "collective_build_root": str(COLLECTIVE_BUILD_ROOT),
        "collective_run_tag": COLLECTIVE_RUN_TAG,
        "scheduler_sha256": "36fc30211eb512816aae3dc312d5f568a4b463197e62ce87a651b4732eaeedf7",
        "note": "Wall time sampled on a shared host; load1 is recorded per sample.",
    }
    (output / "manifest.json").write_text(json.dumps(manifest, indent=2) + "")

    total = (
        len(args.operations)
        * len(args.hosts)
        * args.repetitions
        * len(args.frameworks)
    )
    completed = 0
    for operation in args.operations:
        for hosts in args.hosts:
            for repetition in range(1, args.repetitions + 1):
                for framework in args.frameworks:
                    completed += 1
                    stem = f"{completed:03d}_{operation}_h{hosts}_r{repetition}_{framework}"
                    log = output / f"{stem}.log"
                    load_before = os.getloadavg()[0]
                    print(
                        f"[{completed:02d}/{total}] START {operation} H{hosts} "
                        f"r{repetition} {framework} load1={load_before:.2f}",
                        flush=True,
                    )
                    try:
                        result = run_ubsim(operation, hosts, repetition, log)
                    except subprocess.TimeoutExpired as error:
                        text = error.stdout or ""
                        if isinstance(text, bytes):
                            text = text.decode(errors="replace")
                        log.write_text(text + "TIMEOUT", errors="replace")
                        result = {
                            "wall_s": "",
                            "return_code": 124,
                            "valid": False,
                            "records": "",
                            "doorbells": "",
                            "flushes": "",
                            "expected_flushes": "",
                            "artifact": "",
                        }
                    load_after = os.getloadavg()[0]
                    row = {
                        "timestamp_utc": utc_now(),
                        "operation": operation,
                        "framework": framework,
                        "hosts": hosts,
                        "repetition": repetition,
                        **result,
                        "load1_before": f"{load_before:.2f}",
                        "load1_after": f"{load_after:.2f}",
                        "command_log": str(log),
                    }
                    append_row(raw_csv, row)
                    print(
                        f"[{completed:02d}/{total}] DONE  valid={result['valid']} "
                        f"rc={result['return_code']} wall_s={result['wall_s']} "
                        f"load1={load_after:.2f}",
                        flush=True,
                    )

    print(f"STABILITY_OUTPUT={output}", flush=True)
    print(f"RAW_SAMPLES={raw_csv}", flush=True)


if __name__ == "__main__":
    main()
