"""Common process and file handling for independent benchmark entry points."""

from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
from pathlib import Path

from .config import build_config
from .runtime import Runtime
from .scale import validate_hosts


class BenchmarkEnvironment:
    """Keep paths and adapter configuration out of the algorithm runner."""

    def __init__(
        self, entry_file: str, build_root_env: str, binary_subdir: str = ""
    ):
        source = Path(entry_file).resolve().parent
        workspace = Path(os.environ.get("UBSIM_WORKSPACE", str(Path.home() / "UBSIM_Workspace")))
        output_root = Path(os.environ.get("UBSIM_BENCHMARK_OUTPUT_ROOT", str(workspace / "benchmarks")))
        self.work = output_root.expanduser().resolve() / source.name
        self.build_root = Path(os.environ.get(build_root_env, str(self.work / "build")))
        self.binary_root = self.build_root / binary_subdir if binary_subdir else self.build_root
        self.runtime = Runtime(self.work, source / "config")
        self.page_size = int(
            os.environ.get(
                "MOE_MAILBOX_PAGE_SIZE",
                os.environ.get("COLLECTIVE_MAILBOX_PAGE_SIZE", "0x1000"),
            ),
            0,
        )

    def require_binaries(self, hosts: int, message: str) -> None:
        for rank in range(hosts):
            if not (self.binary_root / f"h{hosts}_pair" / f"ubsim_rank{rank}").is_file():
                raise RuntimeError(message)

    def build_config(self, case_dir: Path, hosts: int, page_size: int | None = None) -> Path:
        return build_config(
            case_dir, hosts, self.runtime, self.binary_root,
            self.page_size if page_size is None else page_size,
        )


def parse_hosts() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--hosts", type=int, required=True)
    return validate_hosts(parser.parse_args().hosts)


def launch(runtime: Runtime, case_dir: Path, config: Path) -> subprocess.CompletedProcess:
    with (case_dir / "run.log").open("w") as log:
        return subprocess.run(
            ["python3", str(runtime.RUNTIME / "simulate.py"), "-i", str(config)],
            cwd=runtime.RUNTIME,
            stdout=log,
            stderr=subprocess.STDOUT,
            env=runtime.runtime_env(),
            timeout=900,
        )


def read_guest_stdout(case_dir: Path) -> str:
    log_text = (case_dir / "run.log").read_text(errors="replace")
    stdout = ""
    match = re.search(r"Log directory:\s+(\S+)", log_text)
    if match:
        for file in sorted(Path(match.group(1)).glob("gem5-*.stdout.log")):
            stdout += file.read_text(errors="replace")
    return stdout


def finish(case_dir: Path, summary: dict) -> None:
    (case_dir / "summary.json").write_text(json.dumps(summary, indent=2))
    print(json.dumps(summary, indent=2), flush=True)
    if summary["rc"] != 0 or not summary["valid"]:
        raise SystemExit(1)
