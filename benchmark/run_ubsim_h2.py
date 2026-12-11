#!/usr/bin/env python3
"""Legacy H2 compatibility entry for the original MoE Dispatch experiment.

Use ``run_ubsim_scale.py --hosts H`` for the parameterized multi-host path.
This module remains importable because the scalable runner reuses its UBSIM
runtime and base configuration helpers.
"""

from __future__ import annotations

import json
import os
import re
import shutil
import socket
import subprocess
import time
from datetime import datetime
from pathlib import Path


WORK = Path(__file__).resolve().parent
UBSIM = Path(os.environ.get("UBSIM_BASELINE", str(WORK.parent)))
RUNTIME = Path(os.environ.get("UBSIM_RUNTIME", str(UBSIM)))
BASE_CONFIG = UBSIM / "example/gem5-ns3ub-ramulator/ubsim_config_mlp_mailbox_gm_gw.json"
RAMULATOR_CONFIG = UBSIM / "example/gem5-ns3ub-ramulator/ramulator_config.yaml"
GEM5_SE_CONFIG = UBSIM / "sims/gem5_adapter/run_ubsim_se.py"
MAILBOX_VADDR = 0x70000000
MAILBOX_PADDR = 0x80000000
MAILBOX_PAGE_SIZE = 0x1000
MAILBOX_SIZE = 2 * MAILBOX_PAGE_SIZE
RECV_WAIT_PADDR = MAILBOX_PADDR + MAILBOX_SIZE
TOTAL_MAP_SIZE = MAILBOX_SIZE + 0x1000


def runtime_env() -> dict[str, str]:
    env = os.environ.copy()
    ns3_override = os.environ.get("UBSIM_NS3_BINARY")
    override_lib = Path(ns3_override).resolve().parent.parent / "lib" if ns3_override else None
    compat = UBSIM / "sims/ns-3-ub/tools/mlp_sync_sweep/runtime"
    paths = [
        override_lib,
        compat / "old_abi_devs/usr/lib/x86_64-linux-gnu",
        compat / "fmt7_runtime/usr/lib/x86_64-linux-gnu",
        compat / "ubsim_compat_libs/usr/lib/x86_64-linux-gnu",
        compat / "py39_runtime/usr/lib",
        compat / "py39_runtime/usr/lib/x86_64-linux-gnu",
        compat / "compat_devs/usr/lib/x86_64-linux-gnu",
        compat / "build_odtest_libs",
        UBSIM / "sims/ns-3-ub/build-h64/lib",
        UBSIM / "sims/ns-3-ub/build-odtest/lib",
        UBSIM / "sims/ns-3-ub/build/lib",
        UBSIM / "local_lib",
    ]
    old = env.get("LD_LIBRARY_PATH")
    env["LD_LIBRARY_PATH"] = ":".join(str(path) for path in paths if path and path.exists())
    if old:
        env["LD_LIBRARY_PATH"] += ":" + old
    return env


def wrapper_path() -> Path:
    wrapper = WORK / "runtime/gem5_py39_wrapper.sh"
    wrapper.parent.mkdir(parents=True, exist_ok=True)
    wrapper.write_text(
        "#!/usr/bin/env bash\n"
        "set -e\n"
        "export LD_LIBRARY_PATH=\"${LD_LIBRARY_PATH:-}\"\n"
        f"PY39={UBSIM}/sims/ns-3-ub/tools/mlp_sync_sweep/runtime/py39_runtime/usr/lib/python3.9\n"
        "if [ -d \"$PY39/encodings\" ]; then\n"
        "  export PYTHONPATH=\"$PY39:$PY39/lib-dynload:$PY39/site-packages:${PYTHONPATH:-}\"\n"
        "fi\n"
        f"exec {UBSIM}/sims/gem5/build/X86/gem5.opt \"$@\"\n"
    )
    wrapper.chmod(0o755)
    return wrapper


def ns3_wrapper_path() -> Path:
    override = os.environ.get("UBSIM_NS3_BINARY")
    if override:
        binary = Path(override)
        if not binary.is_file():
            raise RuntimeError(f"UBSIM_NS3_BINARY does not exist: {binary}")
    else:
        binary = next(
            (
                candidate
                for candidate in [
                    UBSIM / "sims/ns-3-ub/build-h64/scratch/ns3.44-ub-ubsim-host-default",
                    UBSIM / "sims/ns-3-ub/build-odtest/scratch/ns3.44-ub-ubsim-host-default",
                    UBSIM / "sims/ns-3-ub/build/scratch/ns3.44-ub-ubsim-host-default",
                ]
                if candidate.exists()
            ),
            None,
        )
    if binary is None:
        raise RuntimeError("could not locate ns3 UBSIM binary")
    library_dir = binary.parent.parent / "lib"
    wrapper = WORK / "runtime/ns3_h2_wrapper.sh"
    wrapper.write_text(
        "#!/usr/bin/env bash\nset -e\n"
        f"export LD_LIBRARY_PATH=\"{library_dir}:${{LD_LIBRARY_PATH:-}}\"\n"
        f"exec {binary} \"$@\"\n"
    )
    wrapper.chmod(0o755)
    return wrapper


def reserve_endpoints() -> tuple[str, str]:
    sockets = []
    try:
        for _ in range(2):
            item = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            item.bind(("127.0.0.1", 0))
            sockets.append(item)
        return tuple(f"tcp://127.0.0.1:{item.getsockname()[1]}" for item in sockets)
    finally:
        for item in sockets:
            item.close()


def write_ns3_config(path: Path) -> None:
    path.mkdir(parents=True, exist_ok=True)
    (path / "runlog").mkdir(exist_ok=True)
    (path / "node.csv").write_text(
        "nodeId,nodeType,portNum,forwardDelay\n"
        "0,DEVICE,1,1ns\n1,DEVICE,1,1ns\n"
    )
    (path / "topology.csv").write_text(
        "nodeId1,portId1,nodeId2,portId2,bandwidth,delay\n"
        "0,0,1,0,400Gbps,100ns\n1,0,0,0,400Gbps,100ns\n"
    )
    (path / "routing_table.csv").write_text(
        "nodeId,dstNodeId,dstPortId,outPorts,metrics\n"
        "0,1,0,0,4\n1,0,0,0,4\n"
    )
    (path / "transport_channel.csv").write_text(
        "nodeId1,portId1,tpn1,nodeId2,portId2,tpn2,priority,metric\n"
        "0,0,0,1,0,0,7,4\n0,0,1,1,0,1,8,4\n"
    )
    (path / "traffic.csv").write_text(
        "taskId,sourceNode,destNode,dataSize(Byte),PhysicalAddress,opType,priority,delay,phaseId,dependOnPhases\n"
    )
    attributes = (UBSIM / "example/gem5-ns3ub-ramulator/ns3ub_config/network_attribute.txt").read_text()
    attributes = re.sub(r'global UB_TRACE_ENABLE "true"', 'global UB_TRACE_ENABLE "false"', attributes)
    attributes = re.sub(r'global UB_PARSE_TRACE_ENABLE "true"', 'global UB_PARSE_TRACE_ENABLE "false"', attributes)
    attributes = re.sub(r'global UB_RECORD_PKT_TRACE "true"', 'global UB_RECORD_PKT_TRACE "false"', attributes)
    (path / "network_attribute.txt").write_text(attributes)


def build_config(case_dir: Path) -> Path:
    config = json.loads(BASE_CONFIG.read_text())
    host_endpoint, network_endpoint = reserve_endpoints()
    ns3_path = case_dir / "ns3ub_config"
    write_ns3_config(ns3_path)
    gem5 = wrapper_path()
    ns3 = dict(config["simulators"]["ns3ub-0"])
    ns3["binary"] = str(ns3_wrapper_path())
    ns3["args"] = f"{ns3_path} --control-endpoint {network_endpoint} --control-initial-work"
    ns3["control"] = {"endpoint": network_endpoint, "target": "ns3ub-0"}
    ram = dict(config["simulators"]["ramulator-0"])
    ram["binary"] = str(UBSIM / "bin/ramulator2_adapter")
    ram["args"] = f"--config-file {RAMULATOR_CONFIG} --ports mem-0,mem-1"
    simulators: dict[str, dict] = {"ns3ub-0": ns3, "ramulator-0": ram}
    for rank in range(2):
        target = 1 - rank
        send_page_paddr = MAILBOX_PADDR + rank * MAILBOX_PAGE_SIZE
        binary = WORK / "build/h2" / f"ubsim_rank{rank}"
        simulators[f"gem5-{rank}"] = {
            "host": "local",
            "binary": str(gem5),
            "args": (
                f"--outdir={case_dir}/m5out/gem5-{rank} {GEM5_SE_CONFIG} "
                f"--binary={binary} --ubsim-source-id {rank} "
                f"--ubsim-default-target-id {rank} "
                f"--ubsim-remote-route-base 0x{send_page_paddr:X} "
                f"--ubsim-remote-route-size 0x{MAILBOX_PAGE_SIZE:X} "
                f"--ubsim-remote-route-target-id {target} "
                f"--ubsim-remote-payload-base 0x{MAILBOX_PADDR:X} "
                f"--ubsim-remote-payload-size 0x{MAILBOX_SIZE:X} "
                f"--ubsim-recv-wait-base 0x{RECV_WAIT_PADDR:X} "
                f"--ubsim-recv-wait-size 0x1000 "
                f"--ubsim-map-vaddr 0x{MAILBOX_VADDR:X} "
                f"--ubsim-map-paddr 0x{MAILBOX_PADDR:X} "
                f"--ubsim-map-size 0x{TOTAL_MAP_SIZE:X} --"
            ),
            "role": "gem5",
            "is_master": True,
        }
    config["simulators"] = simulators
    config["connections"] = [
        ["ramulator-0", 0, "ns3ub-0", 0],
        ["ramulator-0", 1, "ns3ub-0", 1],
        ["gem5-0", 0, "ns3ub-0", 2],
        ["gem5-1", 0, "ns3ub-0", 3],
    ]
    config["global_defaults"]["sync_mode"] = "disabled"
    gm = config["gm_gw"]
    # Keep host progress close to the minimum on-demand granularity. A 1 ns
    # quantum lets a receiver outrun a just-arrived all-to-all record before
    # it reaches its dependent load/poll boundary.
    gm["gem5_quantum_ps"] = 50_000
    gm["gem5_min_quantum_ps"] = 50_000
    gm["gem5_max_quantum_ps"] = 1_000_000_000
    gm["adaptive_quantum"] = False
    gm["network_query_interval"] = 1
    gm["recv_wait_min_ready_deliveries"] = 1
    # When every host is blocked on a response-bearing UBSIM operation, host
    # time cannot move the global boundary. Let ns-3 advance by a bounded
    # 1 us of simulated time; it still stops early on a visible delivery.
    gm["equal_time_progress_ps"] = 1_000_000
    gm["max_iterations"] = 100_000
    gm["wall_timeout_sec"] = 900
    gm["ready_timeout_sec"] = 900
    gm["control_timeout_ms"] = max(int(gm.get("control_timeout_ms", 0)), 900_000)
    gm.setdefault("gem5_control", {})["bind_endpoint"] = host_endpoint
    gm.setdefault("network_control", {})["endpoint"] = network_endpoint
    gm["start_sequence"] = ["ns3ub-0", "ramulator-0", "gem5-0", "gem5-1"]
    gm["sync_policy"] = "on_demand"
    output = case_dir / "config.json"
    output.write_text(json.dumps(config, indent=2))
    return output


def main() -> None:
    if not (WORK / "build/h2/ubsim_rank0").exists():
        raise RuntimeError("run build_h2.sh before launching UBSIM")
    root = WORK / "artifacts" / f"ubsim_h2_{datetime.now():%Y%m%d_%H%M%S_%f}"
    root.mkdir(parents=True)
    config = build_config(root)
    start = time.monotonic()
    with (root / "run.log").open("w") as log:
        process = subprocess.run(
            ["python3", str(RUNTIME / "simulate.py"), "-i", str(config)],
            cwd=RUNTIME,
            stdout=log,
            stderr=subprocess.STDOUT,
            env=runtime_env(),
            timeout=900,
        )
    stdout = ""
    log_text = (root / "run.log").read_text(errors="replace")
    match = re.search(r"Log directory:\s+(\S+)", log_text)
    if match:
        for file in sorted(Path(match.group(1)).glob("gem5-*.stdout.log")):
            stdout += file.read_text(errors="replace")
    one_way_probe = os.environ.get("UBSIM_ONE_WAY_PROBE") == "1"
    label = "MOE_DISPATCH_PROBE" if one_way_probe else "MOE_DISPATCH"
    records = re.findall(
        rf"{label} rank=(\d+) sent=(\d+) received=(\d+) checksum=(\d+) expected=(\d+)",
        stdout,
    )
    if one_way_probe:
        expected_counts = {"0": (8, 0), "1": (0, 8)}
        valid = len(records) == 2 and all(
            (int(sent), int(received)) == expected_counts.get(rank)
            and checksum == expected
            for rank, sent, received, checksum, expected in records
        )
    else:
        valid = len(records) == 2 and all(
            int(sent) == 8 and int(received) == 8 and checksum == expected
            for _, sent, received, checksum, expected in records
        )
    summary = {
        "wall_s": time.monotonic() - start,
        "rc": process.returncode,
        "records": records,
        "valid": valid,
        "mode": "one_way_probe" if one_way_probe else "bidirectional",
        "config": str(config),
        "artifact": str(root),
    }
    (root / "summary.json").write_text(json.dumps(summary, indent=2))
    print(json.dumps(summary, indent=2), flush=True)
    if process.returncode != 0 or not valid:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
