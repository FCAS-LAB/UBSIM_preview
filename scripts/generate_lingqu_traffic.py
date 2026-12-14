#!/usr/bin/env python3
"""Generate the reproducible workloads for the 30 Lingqu NS-3-UB cases."""

from __future__ import annotations

import argparse
from collections import Counter
from pathlib import Path
import random
import tempfile

from prepare_ns3ub_case import import_shared, shared_topology, write_csv
from run_ns3ub import ROOT, TRAFFIC_COLUMNS

CASES = ROOT / "benchmark/ns3ub/cases"
CATALOG = CASES / "集合通信"
DEFAULT_TOPOLOGY = CASES / "topoexample/lingqu_512_800g"
CARD_COUNT = 512
TOP_K = 8
KV_FANOUT = 8
KV_CLIENT_COUNT = CARD_COUNT // 2
EP_COUNTS = (128, 256, 512)
KIB = 1024
MIB = KIB**2
TOKEN_EXPERT_BYTES = 7 * KIB
SEED = 0


def paired_nodes():
    nodes = list(range(CARD_COUNT))
    random.Random(SEED).shuffle(nodes)
    midpoint = CARD_COUNT // 2
    return zip(nodes[:midpoint], nodes[midpoint:])


def sender_split(experts: int, batch: int, seed: int = SEED):
    """Share one random top-k across each sender's tokens and partition its total bytes."""
    rng = random.Random(seed)
    nodes = range(experts)
    sender_bytes = batch * TOKEN_EXPERT_BYTES * TOP_K
    for source in nodes:
        destinations = rng.sample(nodes, TOP_K)
        cuts = [0, *sorted(rng.sample(range(1, sender_bytes), TOP_K - 1)), sender_bytes]
        for destination, start, end in zip(destinations, cuts, cuts[1:]):
            if source != destination:
                yield source, destination, end - start


def token_routing(experts: int, batch: int, seed: int = SEED):
    """Sample experts independently for each token and aggregate bytes by endpoint pair."""
    rng = random.Random(seed)
    nodes = range(experts)
    for source in nodes:
        counts = Counter()
        for _ in range(batch):
            counts.update(rng.sample(nodes, TOP_K))
        for destination, count in sorted(counts.items()):
            if source != destination:
                yield source, destination, count * TOKEN_EXPERT_BYTES


def kv_reads(total_bytes: int):
    rng = random.Random(SEED)
    size = total_bytes // KV_FANOUT
    for source in range(KV_CLIENT_COUNT):
        for destination in rng.sample(range(KV_CLIENT_COUNT, CARD_COUNT), KV_FANOUT):
            yield source, destination, size


def traffic_rows(case_id: int):
    start = 0
    if case_id <= 3:
        size = (512, 20, 1)[case_id - 1] * MIB
        writes = ((source, destination, size) for source, destination in paired_nodes())
    elif case_id <= 6:
        total_bytes = (1024, 128, 16)[case_id - 4] * MIB
        # Divide the per-sender budget among the remote ranks with byte-exact equal flows.
        size = total_bytes // (CARD_COUNT - 1)
        writes = ((source, (source + offset) % CARD_COUNT, size)
                  for offset in range(1, CARD_COUNT) for source in range(CARD_COUNT))
    elif case_id <= 15:
        batch_index, ep_index = divmod(case_id - 7, len(EP_COUNTS))
        writes = sender_split(EP_COUNTS[ep_index], (64, 128, 256)[batch_index] * KIB)
    elif case_id <= 24:
        batch_index, ep_index = divmod(case_id - 16, len(EP_COUNTS))
        writes = token_routing(EP_COUNTS[ep_index], (256, 128, 64)[batch_index])
    else:
        variant = (case_id - 25) % 3
        kv_total_bytes = (1024 * MIB, 512 * MIB, 16 * KIB)[variant]
        # MEM packets encode the task ID in a 16-bit wire field. Assign the read IDs first.
        for task_id, (source, destination, read_size) in enumerate(kv_reads(kv_total_bytes)):
            yield task_id, source, destination, read_size, "MEM_LOAD", 1, "0ns", 0, ""
        start = KV_CLIENT_COUNT * KV_FANOUT
        seed = variant + 1
        writes = (sender_split(256, 64 * KIB, seed) if case_id <= 27
                  else token_routing(256, 256, seed))

    for task_id, (source, destination, size) in enumerate(writes, start):
        yield task_id, source, destination, size, "URMA_WRITE", 7, "0ns", 0, ""


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=CATALOG,
                        help="case tree to populate (defaults to the tracked case tree)")
    parser.add_argument("--case", action="append", type=int, choices=range(1, 31),
                        metavar="ID", help="generate this case ID, repeatable (default all)")
    args = parser.parse_args()
    catalog = {int(path.parent.name.split("_", 1)[0]): path.parent.relative_to(CATALOG)
               for path in CATALOG.glob("**/[0-9][0-9]_*/traffic.csv")}
    if sorted(catalog) != list(range(1, 31)):
        parser.error("expected the tracked case directories for IDs 01–30")

    try:
        with tempfile.TemporaryDirectory(prefix="lingqu-traffic-") as staging:
            traffic = Path(staging) / "traffic.csv"
            for case_id in sorted(set(args.case or catalog)):
                case = args.output / catalog[case_id]
                topology = shared_topology(case) or DEFAULT_TOPOLOGY
                write_csv(traffic, TRAFFIC_COLUMNS, traffic_rows(case_id))
                import_shared(case, topology.resolve(), traffic)
    except (OSError, ValueError) as error:
        parser.exit(2, f"{parser.prog}: {error}\n")


if __name__ == "__main__":
    main()
