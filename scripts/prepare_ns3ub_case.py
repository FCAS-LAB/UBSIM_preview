#!/usr/bin/env python3
"""Generate native CSVs for the candidate Lingqu fabric and import traffic unchanged."""

from __future__ import annotations

import argparse
import csv
import hashlib
import os
import re
from collections import Counter
from itertools import combinations
from pathlib import Path

from run_ns3ub import ROOT, TRAFFIC_COLUMNS, TrafficTask, read_traffic

NETWORK_TEMPLATE = ROOT / "benchmark/ns3ub/cases/topoexample/base_32/network_attribute.txt"
NODE_COLUMNS = ("nodeId", "nodeType", "portNum", "allocationDelay", "forwardDelay")
LINK_COLUMNS = ("nodeId1", "portId1", "nodeId2", "portId2", "bandwidth", "delay")
ROUTE_COLUMNS = ("nodeId", "dstNodeId", "dstPortId", "outPorts", "metrics")
CHANNEL_COLUMNS = ("nodeId1", "portId1", "tpn1", "nodeId2", "portId2", "tpn2", "priority", "metric")
VL_COUNT = 8
TOPOLOGY_FILES = ("node.csv", "topology.csv", "routing_table.csv")
ATTRIBUTES = "network_attribute.txt"
COMPETITION_TIMING = """default ns3::UbSwitch::SwitchFabricRate "102400Gbps"
default ns3::UbApp::EnablePlannedTpConnectionDestroy "false"
default ns3::UbQueueManager::ReservePerQueueBytes "12582912"
default ns3::UbController::InitiatorProtocolDispatchDelay "+628ns"
default ns3::UbTransaction::TargetExecutionDelay "+480ns"
default ns3::UbController::InitiatorProtocolCompletionVisibilityDelay "+280ns"
"""


def write_csv(path: Path, header, rows) -> None:
    with path.open("w", newline="") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(header)
        writer.writerows(rows)


def routes(cards: int, leaf_capacity: int, leaf_count: int, spine_count: int):
    lanes_per_spine = leaf_capacity // spine_count if spine_count else 0
    for destination in range(cards):
        home_leaf, access_port = divmod(destination, leaf_capacity)
        for card in range(cards):
            if card != destination:
                metric = 2 if card // leaf_capacity == home_leaf else 4
                yield card, destination, 0, 0, metric
        for leaf in range(leaf_count):
            if leaf == home_leaf:
                yield cards + leaf, destination, 0, access_port, 1
            else:
                uplinks = " ".join(map(str, range(leaf_capacity, 2 * leaf_capacity)))
                yield cards + leaf, destination, 0, uplinks, " ".join(["3"] * leaf_capacity)
        spine_ports = " ".join(map(str, range(home_leaf * lanes_per_spine, (home_leaf + 1) * lanes_per_spine)))
        for spine in range(spine_count):
            yield cards + leaf_count + spine, destination, 0, spine_ports, " ".join(["2"] * lanes_per_spine)


def tp_channels(tasks: dict[int, TrafficTask], leaves: dict[int, int], full_mesh: int | None = None):
    pairs = {
        (*sorted((task.source, task.destination)), task.priority)
        for task in tasks.values()
        if task.operation == "URMA_WRITE"
    }
    if full_mesh is not None:
        pairs.update((a, b, 7) for a, b in combinations(range(full_mesh), 2))
    next_tpn = Counter()
    for left, right, priority in sorted(pairs):
        metric = 2 if leaves[left] == leaves[right] else 4
        yield left, 0, next_tpn[left], right, 0, next_tpn[right], priority, metric
        next_tpn.update((left, right))


def read_workload(case: Path, traffic: Path | None, leaves: dict[int, int]):
    target = case / "traffic.csv"
    lock = case / "traffic.sha256"
    original = traffic or target
    payload = original.read_bytes() if traffic or target.is_file() else None
    tasks = read_traffic(payload) if payload is not None else {}
    if traffic and not tasks:
        raise ValueError("The supplied traffic.csv contains no tasks")
    existing = target.read_bytes() if target.is_file() else None
    if existing is not None and existing != payload and read_traffic(existing):
        raise ValueError(f"{target} already contains a workload. Use a separate case directory.")
    digest = hashlib.sha256(payload).hexdigest() if tasks else None
    if lock.exists() and lock.read_text().split()[:1] != [digest]:
        raise ValueError(f"Traffic does not match {lock}. Use a separate case directory.")

    for task in tasks.values():
        if task.source not in leaves or task.destination not in leaves or task.source == task.destination:
            raise ValueError(f"Task {task.task_id} requires distinct DEVICE IDs in the case topology")
        if task.priority >= VL_COUNT:
            raise ValueError(f"Task {task.task_id} exceeds the one-to-one 8-VL mapping")
    memory_priorities = {task.priority for task in tasks.values() if task.operation != "URMA_WRITE"}
    if len(memory_priorities) > 1:
        raise ValueError("The native MEM model has one configured queue priority. Mixed MEM priorities require an extension.")
    mem_priority = next(iter(memory_priorities), None)
    return tasks, payload, digest, mem_priority


def write_workload(case: Path, tasks: dict[int, TrafficTask], payload: bytes | None,
                   digest: str | None, leaves: dict[int, int],
                   full_mesh: int | None = None) -> None:
    write_csv(case / "transport_channel.csv", CHANNEL_COLUMNS, tp_channels(tasks, leaves, full_mesh))
    target = case / "traffic.csv"
    if payload is not None and digest is not None:
        if not target.exists() or target.read_bytes() != payload:
            target.write_bytes(payload)
        (case / "traffic.sha256").write_text(f"{digest}  traffic.csv\n")
    elif not target.exists():
        write_csv(target, TRAFFIC_COLUMNS, [])
    print(f"traffic SHA256: {digest}" if digest else "Awaiting original traffic.csv")


def with_memory_priority(attributes: str, priority: int | None) -> str:
    if priority is None:
        return attributes
    key = "ns3::UbLdstInstance::QueuePriority"
    setting = f'default {key} "{priority}"'
    attributes, count = re.subn(rf'^default\s+{key}\s+"[^"]+"', setting, attributes, flags=re.M)
    if count == 0:
        attributes = f"{attributes.rstrip()}\n{setting}\n"
    return attributes


def shared_topology(case: Path) -> Path | None:
    paths = [case / name for name in TOPOLOGY_FILES]
    if any(path.is_symlink() for path in paths):
        roots = {path.resolve().parent for path in paths if path.is_symlink()}
        if not all(path.is_symlink() for path in paths) or len(roots) != 1:
            raise ValueError(f"{case} must link all topology CSVs from the same shared directory")
        return roots.pop()
    return None


def link_config(source: Path, destination: Path) -> None:
    if destination.is_symlink() and destination.resolve() == source.resolve():
        return
    if destination.is_symlink() or destination.exists():
        destination.unlink()
    destination.symlink_to(os.path.relpath(source, destination.parent.resolve()))


def import_shared(case: Path, topology: Path, traffic: Path | None, *,
                  full_mesh: int | None = None) -> None:
    if case.resolve() == topology:
        raise ValueError("Use a case directory separate from the shared topology")
    for name in TOPOLOGY_FILES:
        destination = case / name
        if destination.exists() and not destination.is_symlink():
            raise ValueError(f"{destination} is a standalone config. Use a separate case directory.")
        if not (topology / name).is_file():
            raise ValueError(f"{topology / name} is missing")

    cards = set()
    with (topology / "node.csv").open(newline="") as stream:
        for row in csv.DictReader(stream):
            if row["nodeType"] == "DEVICE":
                first, _, last = row["nodeId"].partition("..")
                if row["portNum"] != "1":
                    raise ValueError("The shared Clos importer requires a single access port per DEVICE")
                cards.update(range(int(first), int(last or first) + 1))

    leaves = {}
    with (topology / "topology.csv").open(newline="") as stream:
        for row in csv.DictReader(stream):
            first, second = int(row["nodeId1"]), int(row["nodeId2"])
            if (first in cards) != (second in cards):
                card, leaf = (first, second) if first in cards else (second, first)
                if card in leaves:
                    raise ValueError(f"DEVICE {card} has multiple access links")
                leaves[card] = leaf
    if not cards or cards != leaves.keys():
        raise ValueError("Every DEVICE must have a single access link to its leaf switch")

    tasks, payload, digest, mem_priority = read_workload(case, traffic, leaves)
    source_attributes = topology / ATTRIBUTES
    shared_attributes = source_attributes.read_text()
    attributes = shared_attributes
    case_attributes = case / ATTRIBUTES
    # Retain explicit case attributes when importing again against the same topology.
    same_topology = all(
        (case / name).is_symlink() and (case / name).resolve() == (topology / name).resolve()
        for name in TOPOLOGY_FILES
    )
    if same_topology and case_attributes.is_file() and not case_attributes.is_symlink():
        attributes = case_attributes.read_text()
    configured_attributes = with_memory_priority(attributes, mem_priority)

    case.mkdir(parents=True, exist_ok=True)
    for name in TOPOLOGY_FILES:
        link_config(topology / name, case / name)
    if configured_attributes == shared_attributes:
        link_config(source_attributes, case_attributes)
    else:
        # Never write through a case's link to the common profile.
        if case_attributes.is_symlink():
            case_attributes.unlink()
        case_attributes.write_text(configured_attributes)
    write_workload(case, tasks, payload, digest, leaves, full_mesh)
    print(f"{case}: shared topology {topology}")


def prepare(case: Path, cards: int, rate: int, traffic: Path | None, *, competition: bool = False) -> None:
    endpoint_ports = 12800 // rate
    if not endpoint_ports <= cards <= 512 or cards & (cards - 1):
        raise ValueError(f"--cards must be a power of two between {endpoint_ports} and 512 at {rate} Gbps")
    switch_ports = 102400 // rate
    leaf_capacity = switch_ports // 2
    leaf_count = max(1, cards // leaf_capacity)
    spine_count = leaf_count // 2
    end = cards + leaf_count + spine_count - 1

    leaves = {card: card // leaf_capacity for card in range(cards)}
    tasks, payload, digest, mem_priority = read_workload(case, traffic, leaves)
    attributes = NETWORK_TEMPLATE.read_text()
    attributes = re.sub(r'(::UbDataRate )"\d+Gbps"', rf'\g<1>"{rate}Gbps"', attributes)
    if competition:
        attributes = attributes.replace('UB_TRACE_ENABLE "true"', 'UB_TRACE_ENABLE "false"')
        attributes = attributes.replace('AllocationTime "+0ns"', 'AllocationTime "+6670ps"')
        attributes += "\n" + COMPETITION_TIMING
    case.mkdir(parents=True, exist_ok=True)
    nodes = [
        (f"{first}..{first + endpoint_ports - 1}", "DEVICE", 1, "0ns", "0ns")
        for first in range(0, cards, endpoint_ports)
    ]
    nodes.append((str(cards) if cards == end else f"{cards}..{end}", "SWITCH", switch_ports, "", "150ns"))
    write_csv(case / "node.csv", NODE_COLUMNS, nodes)

    links = []
    for card in range(cards):
        leaf, port = divmod(card, leaf_capacity)
        links.append((card, 0, cards + leaf, port, f"{rate}Gbps", "30ns"))
    if spine_count:
        lanes_per_spine = leaf_capacity // spine_count
        for leaf in range(leaf_count):
            for spine in range(spine_count):
                for lane in range(lanes_per_spine):
                    leaf_port = leaf_capacity + spine * lanes_per_spine + lane
                    spine_port = leaf * lanes_per_spine + lane
                    links.append((cards + leaf, leaf_port, cards + leaf_count + spine,
                                  spine_port, f"{rate}Gbps", "30ns"))
    write_csv(case / "topology.csv", LINK_COLUMNS, links)
    write_csv(case / "routing_table.csv", ROUTE_COLUMNS, routes(cards, leaf_capacity, leaf_count, spine_count))
    (case / ATTRIBUTES).write_text(with_memory_priority(attributes, mem_priority))
    write_workload(case, tasks, payload, digest, leaves)

    endpoint_groups = cards // endpoint_ports
    print(f"{case}: {cards} cards, {leaf_count} leaf / {spine_count} spine switches, "
          f"{endpoint_groups} endpoint groups × {endpoint_ports} × {rate} Gbps")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("case", type=Path, help="output case directory")
    parser.add_argument("--cards", type=int, help="DEVICE count for a new standalone topology (default 512)")
    parser.add_argument("--port-rate", type=int, choices=(400, 800), metavar="GBPS")
    parser.add_argument("--traffic", type=Path, help="official traffic.csv to copy byte-for-byte")
    parser.add_argument("--competition-timing", action="store_true", help="apply the Lingqu timing and switch fabric limits")
    parser.add_argument("--topology", type=Path, help="link an existing shared Clos topology")
    args = parser.parse_args()
    try:
        topology = args.topology.resolve() if args.topology else shared_topology(args.case)
        if topology is not None:
            if args.cards is not None or args.port_rate is not None or args.competition_timing:
                parser.error("shared cases inherit size, port rate and timing from their topology")
            import_shared(args.case, topology, args.traffic)
        else:
            prepare(args.case, args.cards if args.cards is not None else 512,
                    args.port_rate if args.port_rate is not None else 400, args.traffic,
                    competition=args.competition_timing)
    except (OSError, ValueError) as error:
        parser.exit(2, f"{parser.prog}: {error}\n")


if __name__ == "__main__":
    main()
