#!/usr/bin/env python3
"""Run page-addressed MoE Dispatch on UBSIM OD for H2/H4/H8."""

from __future__ import annotations

import argparse
import json
import os
import re
import socket
import subprocess
import time
from datetime import datetime
from pathlib import Path

import run_ubsim_h2 as base


WORK = Path(__file__).resolve().parent
BUILD_ROOT = Path(os.environ.get("MOE_DISPATCH_BUILD_ROOT", str(WORK / "build")))
PAGE_SIZE = 0x1000
EVENT_ALIAS_VADDR = int(os.environ.get("COLLECTIVE_EVENT_ALIAS_VADDR", "0x71000000"), 0)
MAX_ROUTE_MAP_BYTES = int(os.environ.get("UBSIM_MAX_ROUTE_MAP_BYTES", "0x10000000"), 0)


def direct_port(node: int, peer: int) -> int:
    return peer if peer < node else peer - 1


def write_ns3_config(path: Path, hosts: int) -> None:
    path.mkdir(parents=True, exist_ok=True)
    (path / "runlog").mkdir(exist_ok=True)
    nodes = ["nodeId,nodeType,portNum,forwardDelay"]
    nodes.extend(f"{rank},DEVICE,{hosts - 1},1ns" for rank in range(hosts))
    topology = ["nodeId1,portId1,nodeId2,portId2,bandwidth,delay"]
    routes = ["nodeId,dstNodeId,dstPortId,outPorts,metrics"]
    channels = ["nodeId1,portId1,tpn1,nodeId2,portId2,tpn2,priority,metric"]
    for left in range(hosts):
        for right in range(left + 1, hosts):
            left_port = direct_port(left, right)
            right_port = direct_port(right, left)
            topology.extend([
                f"{left},{left_port},{right},{right_port},400Gbps,100ns",
                f"{right},{right_port},{left},{left_port},400Gbps,100ns",
            ])
            routes.extend([
                f"{left},{right},{right_port},{left_port},4",
                f"{right},{left},{left_port},{right_port},4",
            ])
            left_tpn_priority7 = left_port
            right_tpn_priority7 = right_port
            left_tpn_priority8 = left_port + hosts - 1
            right_tpn_priority8 = right_port + hosts - 1
            channels.extend([
                f"{left},{left_port},{left_tpn_priority7},"
                f"{right},{right_port},{right_tpn_priority7},7,4",
                f"{left},{left_port},{left_tpn_priority8},"
                f"{right},{right_port},{right_tpn_priority8},8,4",
            ])
    (path / "node.csv").write_text("\n".join(nodes) + "\n")
    (path / "topology.csv").write_text("\n".join(topology) + "\n")
    (path / "routing_table.csv").write_text("\n".join(routes) + "\n")
    (path / "transport_channel.csv").write_text("\n".join(channels) + "\n")
    (path / "traffic.csv").write_text(
        "taskId,sourceNode,destNode,dataSize(Byte),PhysicalAddress,"
        "opType,priority,delay,phaseId,dependOnPhases\n"
    )
    attributes = (base.UBSIM / "example/gem5-ns3ub-ramulator/ns3ub_config/network_attribute.txt").read_text()
    attributes = re.sub(r'global UB_TRACE_ENABLE "true"', 'global UB_TRACE_ENABLE "false"', attributes)
    attributes = re.sub(r'global UB_PARSE_TRACE_ENABLE "true"', 'global UB_PARSE_TRACE_ENABLE "false"', attributes)
    attributes = re.sub(r'global UB_RECORD_PKT_TRACE "true"', 'global UB_RECORD_PKT_TRACE "false"', attributes)
    (path / "network_attribute.txt").write_text(attributes)


def gem5_wrapper_path() -> tuple[Path, Path]:
    binary = Path(os.environ.get("UBSIM_GEM5_BINARY", str(base.UBSIM / "sims/gem5/build/X86/gem5.opt")))
    config = Path(os.environ.get("UBSIM_GEM5_CONFIG", str(WORK / "gem5_multiroute/run_ubsim_se.py")))
    debug_flags = os.environ.get("UBSIM_GEM5_DEBUG_FLAGS", "").strip()
    debug_args = f" --debug-flags={debug_flags}" if debug_flags else ""
    if not binary.is_file() or not config.is_file():
        raise RuntimeError(f"missing isolated gem5 binary/config: {binary} {config}")
    wrapper = WORK / "runtime/gem5_multiroute_wrapper.sh"
    wrapper.parent.mkdir(parents=True, exist_ok=True)
    wrapper.write_text(
        "#!/usr/bin/env bash\nset -e\n"
        "export LD_LIBRARY_PATH=\"${LD_LIBRARY_PATH:-}\"\n"
        f"PY39={base.UBSIM}/sims/ns-3-ub/tools/mlp_sync_sweep/runtime/py39_runtime/usr/lib/python3.9\n"
        "if [ -d \"$PY39/encodings\" ]; then\n"
        "  export PYTHONPATH=\"$PY39:$PY39/lib-dynload:$PY39/site-packages:${PYTHONPATH:-}\"\n"
        "fi\n"
        "if [ \"$UBSIM_SYNC_STRACE\" = 1 ] && printf \"%s\n\" \"$@\" | grep -q gem5-0; then\n"
        "  TRACE_DIR=\"\"; for arg in \"$@\"; do case \"$arg\" in --outdir=*) TRACE_DIR=$(printf \"%s\" \"$arg\" | sed \"s/^--outdir=//\");; esac; done\n"
        "  mkdir -p \"$TRACE_DIR\"\n"
        f"  exec strace -ff -ttt -T -e trace=poll,ppoll,select,pselect6,recvfrom,recvmsg,sendto,sendmsg -o \"$TRACE_DIR/sync.strace\" {binary}{debug_args} \"$@\"\n"
        "fi\n"
        f"exec {binary}{debug_args} \"$@\"\n"
    )
    wrapper.chmod(0o755)
    return wrapper, config


def reserve_endpoints() -> tuple[str, str]:
    sockets: list[socket.socket] = []
    try:
        for _ in range(2):
            item = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            item.bind(("127.0.0.1", 0))
            sockets.append(item)
        return tuple(f"tcp://127.0.0.1:{item.getsockname()[1]}" for item in sockets)  # type: ignore[return-value]
    finally:
        for item in sockets:
            item.close()


def build_config(case_dir: Path, hosts: int) -> Path:
    config = json.loads(base.BASE_CONFIG.read_text())
    map_uncacheable = os.environ.get("UBSIM_MAP_UNCACHEABLE", "").strip().lower() in {
        "1", "true", "yes", "on"
    }
    map_cache_args = " --ubsim-map-uncacheable" if map_uncacheable else ""
    host_endpoint, network_endpoint = reserve_endpoints()
    ns3_path = case_dir / "ns3ub_config"
    write_ns3_config(ns3_path, hosts)
    gem5, gem5_config = gem5_wrapper_path()

    ns3 = dict(config["simulators"]["ns3ub-0"])
    ns3["binary"] = str(base.ns3_wrapper_path())
    ns3["args"] = str(ns3_path)
    ram = dict(config["simulators"]["ramulator-0"])
    ram["binary"] = str(base.UBSIM / "bin/ramulator2_adapter")
    ram["args"] = f"--config-file {base.RAMULATOR_CONFIG} --ports " + ",".join(
        f"mem-{rank}" for rank in range(hosts)
    )
    simulators: dict[str, dict] = {"ns3ub-0": ns3, "ramulator-0": ram}
    rounds = int(os.environ.get("COLLECTIVE_ROUNDS", "1"))
    route_page_count = hosts * hosts * rounds
    mailbox_size = route_page_count * PAGE_SIZE
    if mailbox_size > MAX_ROUTE_MAP_BYTES:
        raise RuntimeError(
            f"mapping capacity exceeded: hosts={hosts} pages={route_page_count} "
            f"bytes={mailbox_size} limit={MAX_ROUTE_MAP_BYTES}"
        )
    if base.MAILBOX_PADDR % PAGE_SIZE != 0:
        raise RuntimeError("route_base is not 4KiB aligned")
    route_targets = ",".join(str(page % hosts) for page in range(route_page_count))
    total_map_size = mailbox_size + PAGE_SIZE
    if base.MAILBOX_VADDR + total_map_size > EVENT_ALIAS_VADDR:
        raise RuntimeError(
            f"mapping capacity exceeded: mailbox_end=0x{base.MAILBOX_VADDR + total_map_size:X} "
            f"event_alias=0x{EVENT_ALIAS_VADDR:X}"
        )
    recv_wait_paddr = base.MAILBOX_PADDR + mailbox_size
    event_args = (
        f"--ubsim-event-map-vaddr 0x{EVENT_ALIAS_VADDR:X} "
        f"--ubsim-event-map-paddr 0x{base.MAILBOX_PADDR:X} "
        f"--ubsim-event-map-size 0x{mailbox_size:X}"
    )
    # Probe with the existing gem5_page_route.opt interface: it accepts
    # page-size and target-count, but not the newer page-count/table params.
    route_page_args = (
        f"--ubsim-remote-route-page-size 0x{PAGE_SIZE:X} "
        f"--ubsim-remote-route-target-count {hosts} "
    )

    for rank in range(hosts):
        binary = BUILD_ROOT / f"h{hosts}_pair" / f"ubsim_rank{rank}"
        simulators[f"gem5-{rank}"] = {
            "host": "local",
            "binary": str(gem5),
            "args": (
                f"--outdir={case_dir}/m5out/gem5-{rank} {gem5_config} "
                f"--binary={binary} --ubsim-source-id {rank} "
                f"--ubsim-default-target-id {rank} "
                f"--ubsim-remote-route-base 0x{base.MAILBOX_PADDR:X} "
                f"--ubsim-remote-route-size 0x{mailbox_size:X} "
                f"--ubsim-remote-route-target-id {rank} "
                f"{route_page_args}"
                f"--ubsim-remote-payload-base 0x{base.MAILBOX_PADDR:X} "
                f"--ubsim-remote-payload-size 0x{mailbox_size:X} "
                f"--ubsim-recv-wait-base 0x{recv_wait_paddr:X} "
                f"--ubsim-recv-wait-size 0x{PAGE_SIZE:X} "
                f"--ubsim-map-vaddr 0x{base.MAILBOX_VADDR:X} "
                f"--ubsim-map-paddr 0x{base.MAILBOX_PADDR:X} "
                f"--ubsim-map-size 0x{total_map_size:X}{map_cache_args} "
                f"{event_args}"
            ),
            "role": "gem5",
            "is_master": True,
        }

    config["simulators"] = simulators
    config["ubsim_route"] = {
        "route_base": hex(base.MAILBOX_PADDR),
        "route_stride": hex(PAGE_SIZE),
        "route_page_count": route_page_count,
        "target_count": hosts,
        "mapping_bytes": mailbox_size,
        "rounds": rounds,
    }
    config["connections"] = [
        ["ramulator-0", rank, "ns3ub-0", rank] for rank in range(hosts)
    ] + [
        [f"gem5-{rank}", 0, "ns3ub-0", hosts + rank] for rank in range(hosts)
    ]
    config["global_defaults"]["sync_mode"] = "required"
    sync_ps = int(os.environ.get("UBSIM_SYNC_INTERVAL_PS", "10000"))
    config["global_defaults"]["sync_interval"] = sync_ps
    config["global_defaults"]["link_latency"] = max(int(config["global_defaults"].get("link_latency", 0)), sync_ps)
    config.pop("gm_gw", None)
    output = case_dir / "config.json"
    output.write_text(json.dumps(config, indent=2))
    return output


def expected_counts(rank: int, hosts: int) -> tuple[int, int]:
    sent = 0
    received = 0
    for source in range(hosts):
        begin = 16 * source // hosts
        end = 16 * (source + 1) // hosts
        for token in range(begin, end):
            for route in range(2):
                destination = (token * 3 + route + 1) % 4 % hosts
                if source == rank and destination != rank:
                    sent += 1
                if destination == rank and source != rank:
                    received += 1
    return sent, received


def expected_transfer_count(source: int, destination: int, hosts: int) -> int:
    count = 0
    begin = 16 * source // hosts
    end = 16 * (source + 1) // hosts
    for token in range(begin, end):
        for route in range(2):
            owner = (token * 3 + route + 1) % 4 % hosts
            if owner == destination:
                count += 1
    return count


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--hosts", type=int, choices=(2, 4, 8, 16, 32), required=True)
    args = parser.parse_args()
    hosts = args.hosts
    for rank in range(hosts):
        if not (BUILD_ROOT / f"h{hosts}_pair" / f"ubsim_rank{rank}").is_file():
            raise RuntimeError("run build_scale.sh before launching UBSIM")
    root = WORK / "artifacts" / f"ubsim_h{hosts}_pair_{datetime.now():%Y%m%d_%H%M%S_%f}"
    root.mkdir(parents=True)
    config = build_config(root, hosts)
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
        r"MOE_DISPATCH rank=(\d+) sent=(\d+) received=(\d+) doorbells_sent=(\d+) doorbells_received=(\d+) checksum=(\d+) expected=(\d+)",
        stdout,
    )
    valid = len(records) == hosts
    for rank_text, sent_text, received_text, doorbells_sent, doorbells_received, checksum, expected in records:
        rank = int(rank_text)
        valid = valid and (int(sent_text), int(received_text)) == expected_counts(rank, hosts)
        active_sent = sum(1 for destination in range(hosts)
                          if destination != rank and
                          expected_transfer_count(rank, destination, hosts) > 0)
        active_received = sum(1 for source in range(hosts)
                              if source != rank and
                              expected_transfer_count(source, rank, hosts) > 0)
        valid = valid and int(doorbells_sent) == active_sent
        valid = valid and int(doorbells_received) == active_received
        valid = valid and checksum == expected
    summary = {
        "hosts": hosts,
        "wall_s": time.monotonic() - start,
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
