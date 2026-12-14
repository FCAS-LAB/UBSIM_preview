#!/usr/bin/env python3
"""Generate native CSVs for the candidate Lingqu fabric and import traffic unchanged."""

from __future__ import annotations

import argparse
import csv
import hashlib
import re
from collections import Counter
from pathlib import Path

from run_ns3ub import ROOT, TRAFFIC_COLUMNS, TrafficTask, read_traffic

NETWORK_TEMPLATE = ROOT / "benchmark/ns3ub/base/network_attribute.txt"
NODE_COLUMNS = ("nodeId", "nodeType", "portNum", "forwardDelay")
LINK_COLUMNS = ("nodeId1", "portId1", "nodeId2", "portId2", "bandwidth", "delay")
ROUTE_COLUMNS = ("nodeId", "dstNodeId", "dstPortId", "outPorts", "metrics")
CHANNEL_COLUMNS = ("nodeId1", "portId1", "tpn1", "nodeId2", "portId2", "tpn2", "priority", "metric")
VL_COUNT = 8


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


def tp_channels(tasks: dict[int, TrafficTask], leaf_capacity: int):
    pairs = {
        (*sorted((task.source, task.destination)), task.priority)
        for task in tasks.values()
        if task.operation == "URMA_WRITE"
    }
    next_tpn = Counter()
    for left, right, priority in sorted(pairs):
        metric = 2 if left // leaf_capacity == right // leaf_capacity else 4
        yield left, 0, next_tpn[left], right, 0, next_tpn[right], priority, metric
        next_tpn.update((left, right))


def prepare(case: Path, cards: int, rate: int, traffic: Path | None) -> None:
    endpoint_ports = 12800 // rate
    if not endpoint_ports <= cards <= 512 or cards & (cards - 1):
        raise ValueError(f"--cards must be a power of two between {endpoint_ports} and 512 at {rate} Gbps")
    switch_ports = 102400 // rate
    leaf_capacity = switch_ports // 2
    leaf_count = max(1, cards // leaf_capacity)
    spine_count = leaf_count // 2
    end = cards + leaf_count + spine_count - 1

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
        if max(task.source, task.destination) >= cards or task.source == task.destination:
            raise ValueError(f"Task {task.task_id} requires distinct card IDs in 0..{cards - 1}")
        if task.priority >= VL_COUNT:
            raise ValueError(f"Task {task.task_id} exceeds the one-to-one 8-VL mapping")
    memory_priorities = {task.priority for task in tasks.values() if task.operation != "URMA_WRITE"}
    if len(memory_priorities) > 1:
        raise ValueError("The native MEM model has one configured queue priority. Mixed MEM priorities require an extension.")
    mem_priority = next(iter(memory_priorities), 1)

    attributes = NETWORK_TEMPLATE.read_text()
    attributes = re.sub(r'(::UbDataRate )"\d+Gbps"', rf'\g<1>"{rate}Gbps"', attributes)
    attributes = re.sub(r'(::QueuePriority )"\d+"', rf'\g<1>"{mem_priority}"', attributes)
    case.mkdir(parents=True, exist_ok=True)
    nodes = [
        (f"{first}..{first + endpoint_ports - 1}", "DEVICE", 1, "0ns")
        for first in range(0, cards, endpoint_ports)
    ]
    nodes.append((str(cards) if cards == end else f"{cards}..{end}", "SWITCH", switch_ports, "150ns"))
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
    write_csv(case / "transport_channel.csv", CHANNEL_COLUMNS, tp_channels(tasks, leaf_capacity))
    (case / "network_attribute.txt").write_text(attributes)
    if tasks:
        if existing != payload:
            target.write_bytes(payload)
        lock.write_text(f"{digest}  traffic.csv\n")
    elif not target.exists():
        write_csv(target, TRAFFIC_COLUMNS, [])

    endpoint_groups = cards // endpoint_ports
    print(f"{case}: {cards} cards, {leaf_count} leaf / {spine_count} spine switches, "
          f"{endpoint_groups} endpoint groups × {endpoint_ports} × {rate} Gbps")
    print(f"traffic SHA256: {digest}" if digest else "Awaiting original traffic.csv")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("case", type=Path, help="output case directory")
    parser.add_argument("--cards", type=int, default=512)
    parser.add_argument("--port-rate", type=int, choices=(400, 800), default=400, metavar="GBPS")
    parser.add_argument("--traffic", type=Path, help="official traffic.csv to copy byte-for-byte")
    args = parser.parse_args()
    try:
        prepare(args.case, args.cards, args.port_rate, args.traffic)
    except (OSError, ValueError) as error:
        parser.exit(2, f"{parser.prog}: {error}\n")


if __name__ == "__main__":
    main()
