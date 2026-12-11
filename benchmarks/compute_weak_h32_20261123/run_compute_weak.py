#!/usr/bin/env python3
import argparse
import csv
import json
import os
import re
import socket
import subprocess
import sys
import time
from datetime import datetime
from pathlib import Path

UBSIM = Path(os.environ.get("UBSIM_BASELINE", "/workspace")).resolve()
WORK = Path(
    os.environ.get(
        "BENCH_WORK_ROOT",
        os.environ.get("MLP_WORK_ROOT", Path(__file__).resolve().parent),
    )
).resolve()
UBSIM_RUNTIME = Path(os.environ.get("UBSIM_RUNTIME", WORK / "ubsim_runtime")).resolve()
TOOL = Path(
    os.environ.get(
        "UBSIM_COMPAT_TOOL",
        UBSIM / "sims/ns-3-ub/tools/mlp_sync_sweep",
    )
).resolve()
BENCH_SRC = Path(
    os.environ.get("BENCH_SRC", WORK / "mlp_mailbox.c")
).resolve()
BENCH_KERNEL_OBJ = os.environ.get("BENCH_KERNEL_OBJ", "")
BENCH_MARKER = os.environ.get("BENCH_MARKER", "mlp64")
BENCH_TOTAL_LABEL = os.environ.get(
    "BENCH_TOTAL_LABEL", "MLP64x256x64"
)
BENCH_SELFTEST_DEFINE = os.environ.get(
    "BENCH_SELFTEST_DEFINE", "MLP_SELFTEST"
)
BENCH_ARTIFACT_STEM = os.environ.get(
    "BENCH_ARTIFACT_STEM", "mlp64x256x64_split_scale"
)
BENCH_EXTRA_DEFINES = [
    value.strip()
    for value in os.environ.get("BENCH_EXTRA_DEFINES", "").split(",")
    if value.strip()
]
BASE_NO_GM = UBSIM / "example/gem5-ns3ub-ramulator/ubsim_config_mlp_mailbox_no_gm_gw.json"
BASE_GM = UBSIM / "example/gem5-ns3ub-ramulator/ubsim_config_mlp_mailbox_gm_gw.json"
RAMULATOR_CONFIG = Path(os.environ.get("UBSIM_RAMULATOR_CONFIG", str(UBSIM / "example/gem5-ns3ub-ramulator/ramulator_config.yaml"))).resolve()
GEM5_SE_CONFIG = Path(os.environ.get("UBSIM_GEM5_CONFIG", str(UBSIM / "sims/gem5_adapter/run_ubsim_se.py"))).resolve()
RAMULATOR_BINARY = Path(os.environ.get("UBSIM_RAMULATOR_BINARY", str(UBSIM / "bin/ramulator2_adapter"))).resolve()
NS3_HOST_BINARY = os.environ.get("UBSIM_NS3_BINARY", "")
GEM5_BINARY = os.environ.get("UBSIM_GEM5_BINARY", str(UBSIM / "sims/gem5/build/X86/gem5.opt"))
CYCLE_PS = 500
MAILBOX_VADDR = "0x70000000"
MAILBOX_PADDR = "0x80000000"


def wrapper_path():
    p = WORK / "runtime/gem5_py39_wrapper.sh"
    p.parent.mkdir(parents=True, exist_ok=True)
    simbricks_lib = os.environ.get("SIMBRICKS_LOCAL_LIB", "/home/zhuting/SimBricks/local_lib")
    p.write_text(f"""#!/usr/bin/env bash
set -e
LIB_PATHS=()
for d in \\
  "{TOOL}/runtime/old_abi_devs/usr/lib/x86_64-linux-gnu" \\
  "{TOOL}/runtime/fmt7_runtime/usr/lib/x86_64-linux-gnu" \\
  "{TOOL}/runtime/ubsim_compat_libs/usr/lib/x86_64-linux-gnu" \\
  "{TOOL}/runtime/py39_runtime/usr/lib" \\
  "{TOOL}/runtime/py39_runtime/usr/lib/x86_64-linux-gnu" \\
  "{TOOL}/runtime/compat_devs/usr/lib/x86_64-linux-gnu" \\
  "{TOOL}/runtime/build_odtest_libs" \\
  "{simbricks_lib}"; do
  [ -d "$d" ] && LIB_PATHS+=("$d")
done
if [ "${{#LIB_PATHS[@]}}" -gt 0 ]; then
  export LD_LIBRARY_PATH="$(IFS=:; echo "${{LIB_PATHS[*]}}"):${{LD_LIBRARY_PATH:-}}"
fi
PY39_STDLIB="{TOOL}/runtime/py39_runtime/usr/lib/python3.9"
if [ -d "$PY39_STDLIB/encodings" ]; then
  export PYTHONPATH="$PY39_STDLIB:$PY39_STDLIB/lib-dynload:$PY39_STDLIB/site-packages:${{PYTHONPATH:-}}"
fi
exec {GEM5_BINARY} "$@"
""")
    p.chmod(0o755)
    return p


def ns3_wrapper_path(binary: Path):
    p = WORK / "runtime/ns3_h64_wrapper.sh"
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(f"""#!/usr/bin/env bash
set -e
LIB_PATHS=()
for d in \
  "{TOOL}/runtime/old_abi_devs/usr/lib/x86_64-linux-gnu" \
  "{TOOL}/runtime/fmt7_runtime/usr/lib/x86_64-linux-gnu" \
  "{TOOL}/runtime/ubsim_compat_libs/usr/lib/x86_64-linux-gnu" \
  "{TOOL}/runtime/compat_devs/usr/lib/x86_64-linux-gnu" \
  "{TOOL}/runtime/build_odtest_libs" \
  "{UBSIM}/sims/ns-3-ub/build-h64/lib" \
  "{UBSIM}/sims/ns-3-ub/build-odtest/lib" \
  "{UBSIM}/sims/ns-3-ub/build/lib"; do
  [ -d "$d" ] && LIB_PATHS+=("$d")
done
if [ "${{#LIB_PATHS[@]}}" -gt 0 ]; then
  export LD_LIBRARY_PATH="$(IFS=:; echo "${{LIB_PATHS[*]}}"):${{LD_LIBRARY_PATH:-}}"
fi
exec {binary} "$@"
""")
    p.chmod(0o755)
    return p


def env():
    out = os.environ.copy()
    paths = [
        str(TOOL / "runtime/old_abi_devs/usr/lib/x86_64-linux-gnu"),
        str(TOOL / "runtime/fmt7_runtime/usr/lib/x86_64-linux-gnu"),
        str(TOOL / "runtime/ubsim_compat_libs/usr/lib/x86_64-linux-gnu"),
        str(TOOL / "runtime/py39_runtime/usr/lib"),
        str(TOOL / "runtime/py39_runtime/usr/lib/x86_64-linux-gnu"),
        str(TOOL / "runtime/compat_devs/usr/lib/x86_64-linux-gnu"),
        str(TOOL / "runtime/build_odtest_libs"),
        str(UBSIM / "sims/ns-3-ub/build-h64/lib"),
        str(UBSIM / "sims/ns-3-ub/build-odtest/lib"),
        str(UBSIM / "sims/ns-3-ub/build-user/lib"),
        str(UBSIM / "sims/ns-3-ub/build/lib"),
        str(UBSIM / "sims/ramulator2"),
        str(UBSIM / "sims/external/ramulator2_ubsim"),
        str(UBSIM / "local_lib"),
        "/home/zhuting/SimBricks/local_lib",
    ]
    if out.get("LD_LIBRARY_PATH"):
        paths.append(out["LD_LIBRARY_PATH"])
    out["LD_LIBRARY_PATH"] = ":".join(paths)
    return out


def build_binaries(iters):
    src = BENCH_SRC
    sender = WORK / "bin/mlp_split_sender"
    reducer = WORK / "bin/mlp_split_reducer"
    sender.parent.mkdir(parents=True, exist_ok=True)
    cmd_base = ["gcc", "-O2", "-ffreestanding", "-fno-builtin", "-static", "-nostdlib", f"-DDEFAULT_ITERS={iters}UL"]
    if getattr(build_binaries, "bench_mode", "mlp") == "sparse":
        cmd_base.append("-DDEFAULT_MODE_SPARSE")
    if getattr(build_binaries, "bench_mode", "mlp") == "shard":
        cmd_base.append("-DDEFAULT_MODE_SHARD")
    subprocess.check_call(cmd_base + ["-o", str(sender), str(src)], cwd=str(WORK))
    subprocess.check_call(cmd_base + ["-DDEFAULT_ROLE_REDUCER", "-o", str(reducer), str(src)], cwd=str(WORK))
    return sender, reducer


def build_shard_binary(
    out: Path,
    iters: int,
    shards: int,
    shard_id: int,
    reducer: bool = False,
    paired_ack: bool = False,
    explicit_recv: bool = False,
    recv_wait_offset: int = 0x1FC0,
) -> Path:
    src = BENCH_SRC
    cmd = [
        "gcc",
        "-O2",
        "-static",
        "-no-pie",
        "-nostdlib",
        "-nostartfiles",
        "-nodefaultlibs",
        "-ffreestanding",
        "-fno-builtin",
        "-fno-pie",
        "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables",
        "-fno-unwind-tables",
        "-Wl,-e,_start",
        "-Wl,--build-id=none",
        f"-DTOTAL_SHARDS={shards + 1}",
        f"-DDEFAULT_SHARD_ID={shard_id}",
    ]
    if reducer:
        cmd.append("-DDEFAULT_ROLE_REDUCER")
    cmd.extend(f"-D{value}" for value in BENCH_EXTRA_DEFINES)
    if paired_ack:
        cmd.append("-DDEFAULT_PAIRED_ACK")
    if explicit_recv:
        cmd.append("-DDEFAULT_EXPLICIT_RECV")
        cmd.append(f"-DDEFAULT_RECV_WAIT_OFFSET=0x{recv_wait_offset:X}UL")
    print(
        "BUILD_BENCH_SHARD",
        f"out={out}",
        f"worker_shards={shards}",
        f"total_shards={shards + 1}",
        f"shard_id={shard_id}",
        f"role={'reducer' if reducer else 'worker'}",
        flush=True,
    )
    link_inputs = [str(src)]
    if BENCH_KERNEL_OBJ:
        link_inputs.append(str(Path(BENCH_KERNEL_OBJ).resolve()))
    subprocess.check_call(
        cmd + ["-o", str(out)] + link_inputs,
        cwd=str(WORK),
    )
    return out


_REFERENCE_CHECKSUMS = {}


def reference_checksum(hosts: int) -> int:
    if hosts in _REFERENCE_CHECKSUMS:
        return _REFERENCE_CHECKSUMS[hosts]

    out = WORK / "bin" / f"bench_selftest_h{hosts}"
    out.parent.mkdir(parents=True, exist_ok=True)
    cmd = [
        "gcc",
        "-O2",
        "-static",
        "-no-pie",
        "-nostdlib",
        "-nostartfiles",
        "-nodefaultlibs",
        "-ffreestanding",
        "-fno-builtin",
        "-fno-pie",
        "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables",
        "-fno-unwind-tables",
        "-Wl,-e,_start",
        "-Wl,--build-id=none",
        f"-DTOTAL_SHARDS={hosts}",
        f"-D{BENCH_SELFTEST_DEFINE}",
        "-o",
        str(out),
        str(BENCH_SRC),
    ]
    cmd.extend(f"-D{value}" for value in BENCH_EXTRA_DEFINES)
    if BENCH_KERNEL_OBJ:
        cmd.append(str(Path(BENCH_KERNEL_OBJ).resolve()))
    subprocess.check_call(cmd, cwd=str(WORK))
    text = subprocess.check_output([str(out)], cwd=str(WORK), text=True)
    match = re.search(
        rf"{re.escape(BENCH_TOTAL_LABEL)} selftest checksum = ([0-9]+)",
        text,
    )
    if not match:
        raise RuntimeError(
            f"Benchmark native self-test did not produce a checksum: {text!r}"
        )
    checksum = int(match.group(1))
    _REFERENCE_CHECKSUMS[hosts] = checksum
    print(f"BENCH_REFERENCE hosts={hosts} checksum={checksum}", flush=True)
    return checksum


def active_pair_indices(hosts: int, args):
    if not getattr(args, "active_pairs", ""):
        return list(range(hosts // 2))
    return [int(x) for x in args.active_pairs.split(",") if x.strip()]


def copy_network_attributes(path: Path):
    src_attr = UBSIM / "example/gem5-ns3ub-ramulator/ns3ub_config/network_attribute.txt"
    text = src_attr.read_text()
    text = text.replace("\r\n", "\n").replace("\r", "\n")
    text = re.sub(r'global UB_TRACE_ENABLE "true"', 'global UB_TRACE_ENABLE "false"', text)
    text = re.sub(r'global UB_PARSE_TRACE_ENABLE "true"', 'global UB_PARSE_TRACE_ENABLE "false"', text)
    text = re.sub(r'global UB_RECORD_PKT_TRACE "true"', 'global UB_RECORD_PKT_TRACE "false"', text)
    with (path / "network_attribute.txt").open("w", newline="\n") as f:
        f.write(text)


def write_ns3_config(path: Path, hosts: int, args):
    path.mkdir(parents=True, exist_ok=True)
    (path / "runlog").mkdir(parents=True, exist_ok=True)
    (path / "node.csv").write_text(f"nodeId,nodeType,portNum,forwardDelay\n0..{hosts-1},DEVICE,1,1ns\n")
    topo = ["nodeId1,portId1,nodeId2,portId2,bandwidth,delay"]
    routes = ["nodeId,dstNodeId,dstPortId,outPorts,metrics"]
    tps = ["nodeId1,portId1,tpn1,nodeId2,portId2,tpn2,priority,metric"]
    task = ["taskId,sourceNode,destNode,dataSize(Byte),PhysicalAddress,opType,priority,delay,phaseId,dependOnPhases"]
    tid = 0
    mailbox_base = int(MAILBOX_PADDR, 16)
    for pair in active_pair_indices(hosts, args):
        p = pair * 2
        q = p + 1
        pair_base = mailbox_base + (p // 2) * 0x1000
        topo += [f"{p},0,{q},0,400Gbps,100ns", f"{q},0,{p},0,400Gbps,100ns"]
        routes += [f"{p},{q},0,0,4", f"{q},{p},0,0,4"]
        tps += [f"{p},0,0,{q},0,0,7,4", f"{p},0,1,{q},0,1,8,4"]
        task += [f"{tid},{p},{q},64,0x{pair_base:X},MEM_STORE,3,0ns,{tid},"]
        tid += 1
        for off in range(8, 64, 8):
            task += [f"{tid},{p},{q},8,0x{pair_base + off:X},MEM_STORE,3,0ns,{tid},"]
            tid += 1
    (path / "topology.csv").write_text("\n".join(topo) + "\n")
    (path / "routing_table.csv").write_text("\n".join(routes) + "\n")
    (path / "transport_channel.csv").write_text("\n".join(tps) + "\n")
    (path / "traffic.csv").write_text("\n".join(task) + "\n")
    copy_network_attributes(path)


def write_shard_ns3_config(path: Path, hosts: int, paired_ack: bool = False):
    path.mkdir(parents=True, exist_ok=True)
    (path / "runlog").mkdir(parents=True, exist_ok=True)
    reducer = hosts - 1
    node_lines = ["nodeId,nodeType,portNum,forwardDelay"]
    for worker in range(hosts - 1):
        node_lines.append(f"{worker},DEVICE,1,1ns")
    node_lines.append(f"{reducer},DEVICE,{hosts - 1},1ns")
    (path / "node.csv").write_text("\n".join(node_lines) + "\n")
    topo = ["nodeId1,portId1,nodeId2,portId2,bandwidth,delay"]
    routes = ["nodeId,dstNodeId,dstPortId,outPorts,metrics"]
    tps = ["nodeId1,portId1,tpn1,nodeId2,portId2,tpn2,priority,metric"]
    task = ["taskId,sourceNode,destNode,dataSize(Byte),PhysicalAddress,opType,priority,delay,phaseId,dependOnPhases"]
    tid = 0
    mailbox_base = int(MAILBOX_PADDR, 16)
    for worker in range(hosts - 1):
        slot_base = mailbox_base + worker * 0x1000
        ack_base = slot_base + 0x800
        topo += [f"{worker},0,{reducer},{worker},400Gbps,100ns", f"{reducer},{worker},{worker},0,400Gbps,100ns"]
        routes += [f"{worker},{reducer},{worker},0,4", f"{reducer},{worker},0,{worker},4"]
        tps += [
            f"{worker},0,0,{reducer},{worker},{worker * 2},7,4",
            f"{worker},0,1,{reducer},{worker},{worker * 2 + 1},8,4",
        ]
        send_phases = []
        task += [f"{tid},{worker},{reducer},64,0x{slot_base:X},MEM_STORE,3,0ns,{tid},"]
        send_phases.append(tid)
        tid += 1
        for off in range(8, 64, 8):
            task += [f"{tid},{worker},{reducer},8,0x{slot_base + off:X},MEM_STORE,3,0ns,{tid},"]
            send_phases.append(tid)
            tid += 1
        if paired_ack:
            deps = " ".join(str(p) for p in send_phases)
            task += [f"{tid},{reducer},{worker},8,0x{ack_base:X},MEM_STORE,3,0ns,{tid},{deps}"]
            tid += 1
    (path / "topology.csv").write_text("\n".join(topo) + "\n")
    (path / "routing_table.csv").write_text("\n".join(routes) + "\n")
    (path / "transport_channel.csv").write_text("\n".join(tps) + "\n")
    (path / "traffic.csv").write_text(
        "taskId,sourceNode,destNode,dataSize(Byte),PhysicalAddress,"
        "opType,priority,delay,phaseId,dependOnPhases\n"
    )
    copy_network_attributes(path)


def gm_controlled_case(case, args):
    return case in {"on_demand", "od_ref"}


def case_gem5_quantum_ps(case, args):
    if case == "od_ref":
        return int(args.event_ref_quantum_ps)
    if case == "on_demand":
        return int(args.od_event_budget_ps)
    return int(args.gem5_quantum_ps)


def control_endpoints(case_dir: Path, count: int = 1):
    del case_dir
    ports = []
    sockets = []
    try:
        for _ in range(count + 1):
            s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            s.bind(("127.0.0.1", 0))
            ports.append(s.getsockname()[1])
            sockets.append(s)
    finally:
        for s in sockets:
            s.close()
    host = f"tcp://127.0.0.1:{ports[0]}"
    networks = [f"tcp://127.0.0.1:{port}" for port in ports[1:]]
    return host, networks


def make_config(case, hosts, case_dir, sender, reducer, args):
    cfg = json.loads((BASE_GM if gm_controlled_case(case, args) else BASE_NO_GM).read_text())
    if args.bench_mode == "shard":
        return make_shard_config(case, hosts, case_dir, sender, reducer, args, cfg)
    if hosts > 2:
        return make_per_pair_config(case, hosts, case_dir, sender, reducer, args, cfg)
    ns3_cfg = case_dir / "ns3ub_config"
    write_ns3_config(ns3_cfg, hosts, args)

    sims = {}
    sims["ns3ub-0"] = cfg["simulators"]["ns3ub-0"]
    sims["ns3ub-0"]["binary"] = str(ns3ub_host_binary())
    sims["ns3ub-0"]["args"] = str(ns3_cfg)
    if gm_controlled_case(case, args):
        host_endpoint, network_endpoints = control_endpoints(case_dir)
        network_endpoint = network_endpoints[0]
        sims["ns3ub-0"]["args"] += f" --control-endpoint {network_endpoint} --control-initial-work"
        sims["ns3ub-0"]["control"] = {"endpoint": network_endpoint}
    ramulator_template = cfg["simulators"]["ramulator-0"]
    active_pairs = active_pair_indices(hosts, args)
    for pair in active_pairs:
        ram = dict(ramulator_template)
        ram["binary"] = str(RAMULATOR_BINARY)
        ram["args"] = f"--config-file {RAMULATOR_CONFIG} --ports mem-0,mem-1"
        sims[f"ramulator-{pair}"] = ram
    w = wrapper_path()
    mailbox_base = int(MAILBOX_PADDR, 16)
    active_hosts = []
    for pair in active_pairs:
        active_hosts += [pair * 2, pair * 2 + 1]
    for i in active_hosts:
        role = "sender" if i % 2 == 0 else "reducer"
        target = i + 1 if role == "sender" else i
        pair_base = mailbox_base + (i // 2) * 0x1000
        pair_paddr = f"0x{pair_base:X}"
        binary = sender if role == "sender" else reducer
        extra = f"--mode {args.bench_mode} --iters {args.iters} --max-polls {args.max_polls}"
        map_cache = "--ubsim-map-uncacheable "
        sims[f"gem5-{i}"] = {
            "host": "local",
            "binary": str(w),
            "args": (
                f"--outdir={case_dir}/m5out/gem5-{i} {GEM5_SE_CONFIG} "
                f"--binary={binary} "
                f"--ubsim-source-id {i} --ubsim-default-target-id {i} "
                f"--ubsim-remote-route-base {pair_paddr} --ubsim-remote-route-size 0x1000 "
                f"--ubsim-remote-route-target-id {target} "
                f"--ubsim-remote-payload-base {pair_paddr} --ubsim-remote-payload-size 0x1000 "
                f"--ubsim-map-vaddr {MAILBOX_VADDR} --ubsim-map-paddr {pair_paddr} --ubsim-map-size 0x1000 {map_cache}"
                f"-- {extra}"
            ),
            "role": "gem5",
            "is_master": True,
        }
    cfg["simulators"] = sims
    cfg["connections"] = []
    for pair in active_pairs:
        p = pair * 2
        cfg["connections"] += [[f"ramulator-{pair}", 0, "ns3ub-0", p], [f"ramulator-{pair}", 1, "ns3ub-0", p + 1]]
    cfg["connections"] += [[f"gem5-{i}", 0, "ns3ub-0", hosts + i] for i in active_hosts]
    if gm_controlled_case(case, args):
        cfg["global_defaults"]["sync_mode"] = "disabled"
        cfg["gm_gw"]["gem5_quantum_ps"] = args.gem5_quantum_ps
        cfg["gm_gw"]["adaptive_quantum"] = args.adaptive_quantum
        cfg["gm_gw"]["gem5_min_quantum_ps"] = args.gem5_min_quantum_ps
        cfg["gm_gw"]["gem5_max_quantum_ps"] = args.gem5_max_quantum_ps
        cfg["gm_gw"]["adaptive_idle_threshold"] = args.adaptive_idle_threshold
        cfg["gm_gw"]["adaptive_growth_factor"] = args.adaptive_growth_factor
        cfg["gm_gw"]["network_query_interval"] = args.network_query_interval
        cfg["gm_gw"]["recv_wait_min_ready_deliveries"] = max(1, hosts - 1)
        cfg["gm_gw"]["max_iterations"] = args.max_iterations
        cfg["gm_gw"]["wall_timeout_sec"] = args.timeout_s
        cfg["gm_gw"]["ready_timeout_sec"] = args.timeout_s
        cfg["gm_gw"]["control_timeout_ms"] = max(int(cfg["gm_gw"].get("control_timeout_ms", 0)), int(args.timeout_s * 1000))
        cfg["gm_gw"].setdefault("gem5_control", {})["bind_endpoint"] = host_endpoint
        cfg["gm_gw"].setdefault("network_control", {})["endpoint"] = network_endpoint
        cfg["gm_gw"]["start_sequence"] = ["ns3ub-0"] + [f"ramulator-{pair}" for pair in active_pairs] + [f"gem5-{i}" for i in active_hosts]
        cfg["gm_gw"]["sync_policy"] = "on_demand" if case == "on_demand" else "fixed_tq"
        if args.bench_mode == "sparse" and args.sparse_host_quantum:
            cfg["gm_gw"]["host_quantum_ps"] = {
                f"gem5-{i}": (args.gem5_quantum_ps if i % 2 == 0 else args.gem5_min_quantum_ps)
                for i in active_hosts
            }
    else:
        n = int(case.split("_")[1])
        sync_ps = n * CYCLE_PS
        cfg["global_defaults"]["sync_interval"] = sync_ps
        cfg["global_defaults"]["link_latency"] = max(cfg["global_defaults"].get("link_latency", 0), sync_ps)
        cfg["global_defaults"]["sync_mode"] = "required"
    out = case_dir / "config.json"
    rendered = json.dumps(cfg, indent=2)

    forbidden_gemm_args = (
        "--ubsim-map-uncacheable",
        "--ubsim-recv-wait-base",
        "--ubsim-event-map-vaddr",
        "--explicit-recv",
    )

    present = [
        arg
        for arg in forbidden_gemm_args
        if arg in rendered
    ]

    if present:
        raise RuntimeError(
            "MLP config contains incompatible recv options: "
            + ", ".join(present)
        )

    out.write_text(rendered)
    return out


def ns3ub_host_binary():
    if NS3_HOST_BINARY:
        candidate = Path(NS3_HOST_BINARY)
        if candidate.exists():
            return ns3_wrapper_path(candidate)
    candidates = [
        UBSIM / "sims/ns-3-ub/build-h64/scratch/ns3.44-ub-ubsim-host-default",
        UBSIM / "sims/ns-3-ub/build/scratch/ns3.44-ub-ubsim-host-default",
        UBSIM / "sims/ns-3-ub/build-user/scratch/ns3.44-ub-ubsim-host-default",
        UBSIM / "sims/ns-3-ub/build-odtest/scratch/ns3.44-ub-ubsim-host-default",
    ]
    for candidate in candidates:
        if candidate.exists():
            return ns3_wrapper_path(candidate)
    return candidates[0]


def make_shard_config(case, hosts, case_dir, sender, reducer, args, cfg):
    print(
        "MLP_RUNTIME_LAYOUT",
        f"hosts={hosts}",
        f"workers={hosts - 1}",
        f"runtime_total_shards={hosts}",
        f"reducer_id={hosts - 1}",
        flush=True,
    )
    ns3_cfg = case_dir / "ns3ub_config_shard"
    write_shard_ns3_config(ns3_cfg, hosts, paired_ack=args.paired_ack)
    case_explicit_recv = False  # MLP uses the validated GEMM mailbox-load path.
    sims = {}
    ns3 = dict(cfg["simulators"]["ns3ub-0"])
    ns3["binary"] = str(ns3ub_host_binary())
    ns3["args"] = str(ns3_cfg)
    if gm_controlled_case(case, args):
        host_endpoint, network_endpoints = control_endpoints(case_dir)
        network_endpoint = network_endpoints[0]
        ns3["args"] += f" --control-endpoint {network_endpoint} --control-initial-work"
        ns3["control"] = {"endpoint": network_endpoint, "target": "ns3ub-0"}
    sims["ns3ub-0"] = ns3

    ram = dict(cfg["simulators"]["ramulator-0"])
    ram["binary"] = str(RAMULATOR_BINARY)
    ram["args"] = f"--config-file {RAMULATOR_CONFIG} --ports " + ",".join(f"mem-{i}" for i in range(hosts))
    sims["ramulator-0"] = ram

    w = wrapper_path()
    map_size = 0x1000
    recv_wait_offset = map_size
    recv_wait_addr = int(MAILBOX_PADDR, 16) + recv_wait_offset
    event_map_args = (
        f"--ubsim-event-map-vaddr 0x{recv_wait_addr:X} "
        f"--ubsim-event-map-paddr 0x{recv_wait_addr:X} "
        f"--ubsim-event-map-size 0x1000 "
        if case_explicit_recv else ""
    )
    reducer_id = hosts - 1
    shard_bin_dir = case_dir / "shard_bins"
    shard_bin_dir.mkdir(parents=True, exist_ok=True)
    for i in range(hosts):
        role = "reducer" if i == reducer_id else "sender"
        route_target = reducer_id
        binary = build_shard_binary(
            shard_bin_dir / ("shard_reducer" if role == "reducer" else f"shard_worker_{i}"),
            args.iters,
            hosts - 1,
            i,
            reducer=(role == "reducer"),
            paired_ack=args.paired_ack,
            explicit_recv=case_explicit_recv,
            recv_wait_offset=recv_wait_offset,
        )
        # The mailbox models an explicit communication/MMIO region, not cached
        # CPU memory. Keep it uncacheable for both fixed-TQ and OD runs so the
        # comparison isolates synchronization policy rather than cache writeback
        # behavior.
        map_cache = ""
        paired_arg = " --paired-ack" if args.paired_ack else ""
        explicit_recv_arg = " --explicit-recv" if case_explicit_recv else ""
        recv_wait_args = (
            f"--ubsim-recv-wait-base 0x{recv_wait_addr:X} --ubsim-recv-wait-size 0x10 "
            if case_explicit_recv else ""
        )
        extra = (
            f"--mode shard --iters {args.iters} --max-polls {args.max_polls} "
            f"--shards {hosts} --shard-id {i}{paired_arg}{explicit_recv_arg}"
        )
        sims[f"gem5-{i}"] = {
            "host": "local",
            "binary": str(w),
            "args": (
                f"--outdir={case_dir}/m5out/gem5-{i} {GEM5_SE_CONFIG} "
                f"--binary={binary} "
                f"--ubsim-source-id {i} --ubsim-default-target-id {i} "
                f"--ubsim-remote-route-base {MAILBOX_PADDR} --ubsim-remote-route-size 0x{map_size:X} "
                f"--ubsim-remote-route-target-id {route_target} "
                f"--ubsim-remote-payload-base {MAILBOX_PADDR} --ubsim-remote-payload-size 0x{map_size:X} "
                f"{recv_wait_args}"
                f"{event_map_args}"
                f"--ubsim-map-vaddr {MAILBOX_VADDR} --ubsim-map-paddr {MAILBOX_PADDR} --ubsim-map-size 0x{map_size:X} {map_cache}"
                f"-- {extra}"
            ),
            "role": "gem5",
            "is_master": True,
        }

    cfg["simulators"] = sims
    cfg["connections"] = [["ramulator-0", i, "ns3ub-0", i] for i in range(hosts)]
    cfg["connections"] += [[f"gem5-{i}", 0, "ns3ub-0", hosts + i] for i in range(hosts)]
    if gm_controlled_case(case, args):
        cfg["global_defaults"]["sync_mode"] = "disabled"
        cfg["gm_gw"]["gem5_quantum_ps"] = case_gem5_quantum_ps(case, args)
        cfg["gm_gw"]["adaptive_quantum"] = args.adaptive_quantum
        cfg["gm_gw"]["gem5_min_quantum_ps"] = min(
            args.gem5_min_quantum_ps,
            args.event_ref_quantum_ps,
            case_gem5_quantum_ps(case, args),
        )
        cfg["gm_gw"]["gem5_max_quantum_ps"] = max(args.gem5_max_quantum_ps, case_gem5_quantum_ps(case, args))
        cfg["gm_gw"]["adaptive_idle_threshold"] = args.adaptive_idle_threshold
        cfg["gm_gw"]["adaptive_growth_factor"] = args.adaptive_growth_factor
        cfg["gm_gw"]["network_query_interval"] = args.network_query_interval
        cfg["gm_gw"]["recv_wait_min_ready_deliveries"] = max(1, hosts - 1)
        cfg["gm_gw"]["max_iterations"] = args.max_iterations
        cfg["gm_gw"]["wall_timeout_sec"] = args.timeout_s
        cfg["gm_gw"]["ready_timeout_sec"] = args.timeout_s
        cfg["gm_gw"]["control_timeout_ms"] = max(int(cfg["gm_gw"].get("control_timeout_ms", 0)), int(args.timeout_s * 1000))
        cfg["gm_gw"].setdefault("gem5_control", {})["bind_endpoint"] = host_endpoint
        cfg["gm_gw"].setdefault("network_control", {})["endpoint"] = network_endpoint
        cfg["gm_gw"]["start_sequence"] = ["ns3ub-0", "ramulator-0"] + [f"gem5-{i}" for i in range(hosts)]
        cfg["gm_gw"]["sync_policy"] = "event_ref" if case == "od_ref" else "on_demand"
    else:
        n = int(case.split("_")[1])
        sync_ps = n * CYCLE_PS
        cfg["global_defaults"]["sync_interval"] = sync_ps
        cfg["global_defaults"]["link_latency"] = max(cfg["global_defaults"].get("link_latency", 0), sync_ps)
        cfg["global_defaults"]["sync_mode"] = "required"
    out = case_dir / "config.json"
    rendered = json.dumps(cfg, indent=2)

    forbidden_gemm_args = (
        "--ubsim-map-uncacheable",
        "--ubsim-recv-wait-base",
        "--ubsim-event-map-vaddr",
        "--explicit-recv",
    )

    present = [
        arg
        for arg in forbidden_gemm_args
        if arg in rendered
    ]

    if present:
        raise RuntimeError(
            "MLP config contains incompatible recv options: "
            + ", ".join(present)
        )

    out.write_text(rendered)
    return out


def make_per_pair_config(case, hosts, case_dir, sender, reducer, args, cfg):
    sims = {}
    conns = []
    active_pairs = active_pair_indices(hosts, args)
    host_endpoint, network_endpoints = control_endpoints(case_dir, max(1, len(active_pairs)))
    ns3_template = cfg["simulators"]["ns3ub-0"]
    ram_template = cfg["simulators"]["ramulator-0"]
    w = wrapper_path()

    for pair in active_pairs:
        ns3_cfg = case_dir / f"ns3ub_config_pair{pair}"
        pair_args = argparse.Namespace(active_pairs="0")
        write_ns3_config(ns3_cfg, 2, pair_args)

        ns3 = dict(ns3_template)
        ns3["binary"] = str(ns3ub_host_binary())
        ns3["args"] = str(ns3_cfg)
        if gm_controlled_case(case, args):
            endpoint = network_endpoints[active_pairs.index(pair)]
            ns3["args"] += f" --control-endpoint {endpoint} --control-initial-work"
            ns3["control"] = {"endpoint": endpoint, "target": f"ns3ub-{pair}"}
        sims[f"ns3ub-{pair}"] = ns3

        ram = dict(ram_template)
        ram["binary"] = str(RAMULATOR_BINARY)
        ram["args"] = f"--config-file {RAMULATOR_CONFIG} --ports mem-0,mem-1"
        sims[f"ramulator-{pair}"] = ram
        conns += [[f"ramulator-{pair}", 0, f"ns3ub-{pair}", 0], [f"ramulator-{pair}", 1, f"ns3ub-{pair}", 1]]

        for local_id, i in enumerate((pair * 2, pair * 2 + 1)):
            role = "sender" if local_id == 0 else "reducer"
            binary = sender if role == "sender" else reducer
            target = 1
            map_cache = "--ubsim-map-uncacheable "
            extra = f"--mode {args.bench_mode} --iters {args.iters} --max-polls {args.max_polls}"
            sims[f"gem5-{i}"] = {
                "host": "local",
                "binary": str(w),
                "args": (
                    f"--outdir={case_dir}/m5out/gem5-{i} {GEM5_SE_CONFIG} "
                    f"--binary={binary} "
                    f"--ubsim-source-id {local_id} --ubsim-default-target-id {local_id} "
                    f"--ubsim-remote-route-base {MAILBOX_PADDR} --ubsim-remote-route-size 0x1000 "
                    f"--ubsim-remote-route-target-id {target} "
                    f"--ubsim-remote-payload-base {MAILBOX_PADDR} --ubsim-remote-payload-size 0x1000 "
                    f"--ubsim-map-vaddr {MAILBOX_VADDR} --ubsim-map-paddr {MAILBOX_PADDR} --ubsim-map-size 0x1000 {map_cache}"
                    f"-- {extra}"
                ),
                "role": "gem5",
                "is_master": True,
            }
            conns.append([f"gem5-{i}", 0, f"ns3ub-{pair}", 2 + local_id])

    if gm_controlled_case(case, args):
        cfg["global_defaults"]["sync_mode"] = "disabled"
        cfg["gm_gw"]["gem5_quantum_ps"] = args.gem5_quantum_ps
        cfg["gm_gw"]["adaptive_quantum"] = args.adaptive_quantum
        cfg["gm_gw"]["gem5_min_quantum_ps"] = args.gem5_min_quantum_ps
        cfg["gm_gw"]["gem5_max_quantum_ps"] = args.gem5_max_quantum_ps
        cfg["gm_gw"]["adaptive_idle_threshold"] = args.adaptive_idle_threshold
        cfg["gm_gw"]["adaptive_growth_factor"] = args.adaptive_growth_factor
        cfg["gm_gw"]["network_query_interval"] = args.network_query_interval
        cfg["gm_gw"]["max_iterations"] = args.max_iterations
        cfg["gm_gw"]["wall_timeout_sec"] = args.timeout_s
        cfg["gm_gw"]["ready_timeout_sec"] = args.timeout_s
        cfg["gm_gw"]["control_timeout_ms"] = max(int(cfg["gm_gw"].get("control_timeout_ms", 0)), int(args.timeout_s * 1000))
        cfg["gm_gw"].setdefault("gem5_control", {})["bind_endpoint"] = host_endpoint
        cfg["gm_gw"]["network_controls"] = [
            {"endpoint": network_endpoints[idx], "target": f"ns3ub-{pair}"}
            for idx, pair in enumerate(active_pairs)
        ]
        if args.pair_local_coordinators:
            cfg["gm_gw"]["pair_local_coordinators"] = True
            cfg["gm_gw"]["pair_local_parallel"] = args.pair_local_parallel
        cfg["gm_gw"]["start_sequence"] = [f"ns3ub-{pair}" for pair in active_pairs] + [f"ramulator-{pair}" for pair in active_pairs] + [f"gem5-{i}" for pair in active_pairs for i in (pair * 2, pair * 2 + 1)]
        cfg["gm_gw"]["sync_policy"] = "on_demand" if case == "on_demand" else "fixed_tq"
        if args.bench_mode == "sparse" and args.sparse_host_quantum:
            cfg["gm_gw"]["host_quantum_ps"] = {
                f"gem5-{i}": (args.gem5_quantum_ps if i % 2 == 0 else args.gem5_min_quantum_ps)
                for pair in active_pairs for i in (pair * 2, pair * 2 + 1)
            }
    else:
        n = int(case.split("_")[1])
        sync_ps = n * CYCLE_PS
        cfg["global_defaults"]["sync_interval"] = sync_ps
        cfg["global_defaults"]["link_latency"] = max(cfg["global_defaults"].get("link_latency", 0), sync_ps)
        cfg["global_defaults"]["sync_mode"] = "required"
    cfg["simulators"] = sims
    cfg["connections"] = conns
    out = case_dir / "config.json"
    rendered = json.dumps(cfg, indent=2)

    forbidden_gemm_args = (
        "--ubsim-map-uncacheable",
        "--ubsim-recv-wait-base",
        "--ubsim-event-map-vaddr",
        "--explicit-recv",
    )

    present = [
        arg
        for arg in forbidden_gemm_args
        if arg in rendered
    ]

    if present:
        raise RuntimeError(
            "MLP config contains incompatible recv options: "
            + ", ".join(present)
        )

    out.write_text(rendered)
    return out


def parse_stats(case_dir, hosts):
    ticks, cycles = [], []
    for i in range(hosts):
        f = case_dir / f"m5out/gem5-{i}/stats.txt"
        if not f.exists():
            continue
        text = f.read_text(errors="ignore")
        mt = re.search(r"^simTicks\s+([0-9]+)", text, re.M)
        cy = re.search(r"^system\.cpu\.numCycles\s+([0-9]+)", text, re.M)
        if mt: ticks.append(int(mt.group(1)))
        if cy: cycles.append(int(cy.group(1)))
    return max(ticks) if ticks else None, max(cycles) if cycles else None


def run_case(root, case, hosts, sender, reducer, args):
    case_dir = root / f"h{hosts}_{case}"
    case_dir.mkdir(parents=True, exist_ok=True)
    cfg = make_config(case, hosts, case_dir, sender, reducer, args)
    start = time.monotonic()
    timed_out = False
    rc = -999
    with (case_dir / "run.log").open("w") as out:
        try:
            p = subprocess.run(
                ["python3", str(UBSIM_RUNTIME / "simulate.py"), "-i", str(cfg)],
                cwd=str(UBSIM_RUNTIME),
                stdout=out,
                stderr=subprocess.STDOUT,
                env=env(),
                timeout=args.timeout_s,
            )
            rc = p.returncode
        except subprocess.TimeoutExpired:
            timed_out = True
    wall = time.monotonic() - start
    log = (case_dir / "run.log").read_text(errors="ignore") if (case_dir / "run.log").exists() else ""
    stdout_log = ""
    m = re.search(r"Log directory:\s+(\S+)", log)
    if m:
        log_dir = Path(m.group(1))
        for f in sorted(log_dir.glob("gem5-*.stdout.log")):
            stdout_log += f.read_text(errors="ignore")
    max_ticks, max_cycles = parse_stats(case_dir, hosts)
    gm_times = [int(v) for v in re.findall(r"(?:GEM5_ADVANCE|HOST_ADVANCE)\s+name=\S+\s+(?:role=\S+\s+)?state=\S+\s+sim_time_ps=([0-9]+)", log)]
    gm_advance_ps = max(gm_times) if gm_times else None
    sparse_polls = [int(v) for v in re.findall(r"sparse reducer: done polls=([0-9]+)", stdout_log)]
    sparse_scores = [int(v) for v in re.findall(r"sparse reducer: done polls=[0-9]+ score=([0-9]+)", stdout_log)]
    shard_polls = [int(v) for v in re.findall(r"shard reducer: done last_poll=([0-9]+)", stdout_log)]
    shard_scores = [int(v) for v in re.findall(r"shard reducer: done last_poll=[0-9]+ score=([0-9]+)", stdout_log)]
    shard_ack_polls = [int(v) for v in re.findall(r"shard worker: recv_ack shard=[0-9]+ poll=([0-9]+)", stdout_log)]
    bench_workers = [
        int(v)
        for v in re.findall(
            rf"{re.escape(BENCH_MARKER)} worker: published shard=([0-9]+)",
            stdout_log,
        )
    ]
    bench_received = [
        int(v)
        for v in re.findall(
            rf"{re.escape(BENCH_MARKER)} reducer: received shard=([0-9]+)",
            stdout_log,
        )
    ]
    bench_checksums = [
        int(v)
        for v in re.findall(
            rf"{re.escape(BENCH_TOTAL_LABEL)} total checksum\s*=\s*([0-9]+)",
            stdout_log,
        )
    ]
    bench_polls = [
        int(v)
        for v in re.findall(
            rf"{re.escape(BENCH_MARKER)} reducer:.*?polls?=([0-9]+)",
            stdout_log,
            re.I,
        )
    ]

    profile_matches = re.findall(
        r"GMGW_PROFILE_POST_DRAIN[^\n]*"
        r"network_total_s=([0-9.]+)",
        log,
    )
    network_total_s = (
        float(profile_matches[-1])
        if profile_matches
        else None
    )

    bench_expected_checksum = reference_checksum(hosts)
    bench_runtime_checksum = (
        bench_checksums[-1]
        if bench_checksums
        else None
    )
    bench_checksum_ok = (
        bench_runtime_checksum == bench_expected_checksum
        if bench_runtime_checksum is not None
        else None
    )
    return {
        "hosts": hosts,
        "case": case,
        "quantum_ps": case_gem5_quantum_ps(case, args) if gm_controlled_case(case, args) else "",
        "wall_s": wall,
        "rc": rc,
        "timed_out": timed_out,
        "max_ticks": max_ticks,
        "max_cycles": max_cycles,
        "gm_advance_ps": gm_advance_ps,
        "sender_done": stdout_log.count("split_mlp sender: part_ready"),
        "reducer_done": stdout_log.count("split_mlp reducer: done"),
        "sparse_sender_done": stdout_log.count("sparse sender: sent"),
        "sparse_reducer_done": stdout_log.count("sparse reducer: done"),
        "sparse_max_polls": max(sparse_polls) if sparse_polls else None,
        "sparse_score_xor": sum(sparse_scores) if sparse_scores else None,
        "shard_worker_done": stdout_log.count("shard worker: sent"),
        "shard_worker_ack": stdout_log.count("shard worker: recv_ack"),
        "shard_reducer_done": stdout_log.count("shard reducer: done"),
        "shard_reducer_recv": stdout_log.count("shard reducer: recv shard="),
        "shard_last_poll": max(shard_polls) if shard_polls else None,
        "shard_ack_last_poll": max(shard_ack_polls) if shard_ack_polls else None,
        "shard_score_xor": sum(shard_scores) if shard_scores else None,
        "bench_worker_done": len(set(bench_workers)),
        "bench_worker_ids": ",".join(
            str(v) for v in sorted(set(bench_workers))
        ),
        "bench_reducer_recv": len(set(bench_received)),
        "bench_reducer_recv_ids": ",".join(
            str(v) for v in sorted(set(bench_received))
        ),
        "bench_reducer_done": len(bench_checksums),
        "bench_expected_checksum": bench_expected_checksum,
        "bench_runtime_checksum": bench_runtime_checksum,
        "bench_checksum_ok": bench_checksum_ok,
        "bench_polls": max(bench_polls) if bench_polls else None,
        "network_total_s": network_total_s,
        "remote_events": log.count("not same source") + log.count("dest="),
        "gem5_advance": len(re.findall(
            r"(?:GEM5_ADVANCE|HOST_ADVANCE\s+name=gem5-[0-9]+)",
            log,
        )),
        "network_advance": log.count("NETWORK_ADVANCE"),
        "config": str(cfg),
        "run_dir": str(case_dir),
    }


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--hosts", default="2")
    ap.add_argument("--cases", default="tq_100,on_demand")
    ap.add_argument("--iters", type=int, default=512)
    ap.add_argument("--max-polls", type=int, default=5000000)
    ap.add_argument("--bench-mode", choices=("mlp", "sparse", "shard"), default="mlp")
    ap.add_argument("--paired-ack", action="store_true",
                    help="experimental shard send/receive ACK path; default keeps the original passive reducer benchmark")
    ap.add_argument("--explicit-recv", action="store_true",
                    help="mark reducer receive loops with a gem5-only recv-wait event for on-demand synchronization")
    ap.add_argument("--sparse-host-quantum", action="store_true")
    ap.add_argument("--pair-local-coordinators", action="store_true")
    ap.add_argument("--pair-local-parallel", action="store_true")
    ap.add_argument("--gem5-quantum-ps", type=int, default=100000)
    ap.add_argument(
        "--od-event-budget-ps",
        type=int,
        default=1000000000,
        help="safety upper bound for strict on-demand host advance; real stops come from send/recv events",
    )
    ap.add_argument("--event-ref-quantum-ps", type=int, default=50000)
    ap.add_argument("--adaptive-quantum", action="store_true")
    ap.add_argument("--no-adaptive-quantum", action="store_false", dest="adaptive_quantum")
    ap.add_argument("--gem5-min-quantum-ps", type=int, default=50000)
    ap.add_argument("--gem5-max-quantum-ps", type=int, default=10000000)
    ap.add_argument("--adaptive-idle-threshold", type=int, default=4)
    ap.add_argument("--adaptive-growth-factor", type=int, default=2)
    ap.add_argument("--network-query-interval", type=int, default=1)
    ap.add_argument("--max-iterations", type=int, default=100000)
    ap.add_argument("--timeout-s", type=int, default=1800)
    ap.add_argument("--active-pairs", default="")
    args = ap.parse_args()

    root = WORK / "artifacts" / f"{BENCH_ARTIFACT_STEM}_{datetime.now().strftime('%Y%m%d_%H%M%S_%f')}"
    root.mkdir(parents=True)
    build_binaries.bench_mode = args.bench_mode
    sender = WORK / "bin/mlp_split_sender"
    reducer = WORK / "bin/mlp_split_reducer"
    rows = []
    for h in [int(x) for x in args.hosts.split(",") if x]:
        for case in [x.strip() for x in args.cases.split(",") if x.strip()]:
            row = run_case(root, case, h, sender, reducer, args)
            rows.append(row)
            with (root / "results.csv").open("w", newline="") as f:
                w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
                w.writeheader()
                w.writerows(rows)
            print("ROW", row, flush=True)
    print(f"ARTIFACT_ROOT={root}")
    failures = [
        row
        for row in rows
        if row["rc"] != 0
        or row["timed_out"]
        or row["bench_worker_done"] != row["hosts"] - 1
        or row["bench_reducer_recv"] != row["hosts"] - 1
        or row["bench_reducer_done"] != 1
        or row["bench_checksum_ok"] is not True
    ]
    if failures:
        print(f"BENCH_SWEEP_FAILED cases={len(failures)}", file=sys.stderr)
        raise SystemExit(1)


if __name__ == "__main__":
    main()


