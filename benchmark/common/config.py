"""Topology and adapter wiring, independent of the guest benchmark algorithm."""

from __future__ import annotations

import json
import os
import re
import socket
from pathlib import Path

from .runtime import Runtime
from .scale import event_alias_vaddr


def direct_port(node: int, peer: int) -> int:
    return peer if peer < node else peer - 1


def write_ns3_config(path: Path, hosts: int, base: Runtime) -> None:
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
    attributes = base.NETWORK_ATTRIBUTES.read_text()
    attributes = re.sub(r'global UB_TRACE_ENABLE "true"', 'global UB_TRACE_ENABLE "false"', attributes)
    attributes = re.sub(r'global UB_PARSE_TRACE_ENABLE "true"', 'global UB_PARSE_TRACE_ENABLE "false"', attributes)
    attributes = re.sub(r'global UB_RECORD_PKT_TRACE "true"', 'global UB_RECORD_PKT_TRACE "false"', attributes)
    (path / "network_attribute.txt").write_text(attributes)


def gem5_wrapper_path(base: Runtime) -> tuple[Path, Path]:
    binary = Path(os.environ.get("UBSIM_GEM5_BINARY", str(base.UBSIM / "sims/gem5/build/X86/gem5.opt")))
    config = Path(
        os.environ.get(
            "UBSIM_GEM5_CONFIG",
            str(base.UBSIM / "sims/gem5_adapter/run_ubsim_se.py"),
        )
    )
    override_wrapper = os.environ.get("UBSIM_GEM5_WRAPPER", "").strip()
    if override_wrapper:
        wrapper = Path(override_wrapper)
        if not wrapper.is_file():
            raise RuntimeError(f"UBSIM_GEM5_WRAPPER does not exist: {wrapper}")
        if not binary.is_file() or not config.is_file():
            raise RuntimeError(f"missing isolated gem5 binary/config: {binary} {config}")
        return wrapper, config
    debug_flags = os.environ.get("UBSIM_GEM5_DEBUG_FLAGS", "").strip()
    debug_args = f" --debug-flags={debug_flags}" if debug_flags else ""
    if not binary.is_file() or not config.is_file():
        raise RuntimeError(f"missing isolated gem5 binary/config: {binary} {config}")
    wrapper = base.WORK / "runtime/gem5_wrapper.sh"
    wrapper.parent.mkdir(parents=True, exist_ok=True)
    wrapper.write_text(
        "#!/usr/bin/env bash\nset -e\n"
        "export LD_LIBRARY_PATH=\"${LD_LIBRARY_PATH:-}\"\n"
        f"PY39={base.UBSIM}/sims/ns-3-ub/tools/mlp_sync_sweep/runtime/py39_runtime/usr/lib/python3.9\n"
        "if [ -d \"$PY39/encodings\" ]; then\n"
        "  export PYTHONPATH=\"$PY39:$PY39/lib-dynload:$PY39/site-packages:${PYTHONPATH:-}\"\n"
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


def build_config(case_dir: Path, hosts: int, base: Runtime, build_root: Path, page_size: int) -> Path:
    config = json.loads(base.BASE_CONFIG.read_text())
    map_uncacheable = os.environ.get("UBSIM_MAP_UNCACHEABLE", "").strip().lower() in {
        "1", "true", "yes", "on"
    }
    map_cache_args = " --ubsim-map-uncacheable" if map_uncacheable else ""
    host_endpoint, network_endpoint = reserve_endpoints()
    ns3_path = case_dir / "ns3ub_config"
    write_ns3_config(ns3_path, hosts, base)
    gem5, gem5_config = gem5_wrapper_path(base)

    ns3 = dict(config["simulators"]["ns3ub-0"])
    ns3["binary"] = str(base.ns3_wrapper_path())
    ns3["args"] = str(ns3_path)
    ns3["control"] = {"endpoint": network_endpoint, "target": "ns3ub-0"}
    ram = dict(config["simulators"]["ramulator-0"])
    ram["binary"] = os.environ.get(
        "UBSIM_RAMULATOR_BINARY",
        str(base.UBSIM / "bin/ramulator2_adapter"),
    )
    ram["args"] = f"--config-file {base.RAMULATOR_CONFIG} --ports " + ",".join(
        f"mem-{rank}" for rank in range(hosts)
    )
    simulators: dict[str, dict] = {"ns3ub-0": ns3, "ramulator-0": ram}
    mailbox_size = hosts * hosts * page_size
    route_page_count = hosts * hosts
    # The current adapter derives page % target_count when the table is absent.
    # Keep the explicit table for small regressions and omit its H² command-line
    # expansion at larger scales.
    table_mode = os.environ.get("UBSIM_ROUTE_TARGET_TABLE", "auto").strip().lower()
    use_route_target_table = table_mode in {"1", "true", "yes", "always"}
    if table_mode == "auto":
        use_route_target_table = hosts <= 64
    route_compat = os.environ.get("UBSIM_ROUTE_COMPAT", "").strip().lower()
    if route_compat in {"page_size_target_count", "legacy"}:
        use_route_target_table = False
    route_target_args = ""
    if use_route_target_table:
        route_target_table = ",".join(str(page % hosts) for page in range(route_page_count))
        route_target_args = f"--ubsim-remote-route-target-table {route_target_table} "
    include_route_page_count = route_compat not in {"page_size_target_count", "legacy"}
    route_page_count_arg = (
        f"--ubsim-remote-route-page-count {route_page_count} "
        if include_route_page_count
        else ""
    )
    recv_wait_paddr = base.MAILBOX_PADDR + mailbox_size
    total_map_size = mailbox_size + page_size
    event_alias = event_alias_vaddr(base.MAILBOX_VADDR, mailbox_size, page_size)
    for rank in range(hosts):
        binary = build_root / f"h{hosts}_pair" / f"ubsim_rank{rank}"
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
                f"--ubsim-remote-route-page-size 0x{page_size:X} "
                f"{route_page_count_arg}"
                f"--ubsim-remote-route-target-count {hosts} "
                f"{route_target_args}"
                f"--ubsim-remote-payload-base 0x{base.MAILBOX_PADDR:X} "
                f"--ubsim-remote-payload-size 0x{mailbox_size:X} "
                f"--ubsim-recv-wait-base 0x{recv_wait_paddr:X} "
                f"--ubsim-recv-wait-size 0x{page_size:X} "
                f"--ubsim-map-vaddr 0x{base.MAILBOX_VADDR:X} "
                f"--ubsim-map-paddr 0x{base.MAILBOX_PADDR:X} "
                f"--ubsim-map-size 0x{total_map_size:X}{map_cache_args} "
                f"--ubsim-event-map-vaddr 0x{event_alias:X} "
                f"--ubsim-event-map-paddr 0x{base.MAILBOX_PADDR:X} "
                f"--ubsim-event-map-size 0x{mailbox_size:X}"
            ),
            "role": "gem5",
            "is_master": True,
        }

    config["simulators"] = simulators
    config["connections"] = [
        ["ramulator-0", rank, "ns3ub-0", rank] for rank in range(hosts)
    ] + [
        [f"gem5-{rank}", 0, "ns3ub-0", hosts + rank] for rank in range(hosts)
    ]
    config["global_defaults"]["sync_mode"] = "required"
    sync_ps = int(os.environ.get("UBSIM_SYNC_INTERVAL_PS", "10000"))
    config["global_defaults"]["sync_interval"] = sync_ps
    config["global_defaults"]["link_latency"] = max(
        int(config["global_defaults"].get("link_latency", 0)), sync_ps
    )
    output = case_dir / "config.json"
    output.write_text(json.dumps(config, indent=2))
    return output


