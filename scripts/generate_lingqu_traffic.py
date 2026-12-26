#!/usr/bin/env python3
"""Generate the reproducible workloads for the 30 Lingqu NS-3-UB cases."""

from __future__ import annotations

import argparse
import csv
from collections import Counter
from pathlib import Path
import subprocess
import sys
import tempfile

from prepare_ns3ub_case import import_shared, shared_topology, write_csv
from run_ns3ub import ROOT, TRAFFIC_COLUMNS
from traffic_maker_merged import generate_pair, generate_race0, generate_race1

CASES = ROOT / "benchmark/ns3ub/cases"
CATALOG = CASES / "集合通信"
DEFAULT_TOPOLOGY = CASES / "topoexample/lingqu_512_800g"
CARD_COUNT = 512
TOP_K = 8
KV_FANOUT = 8
EP_COUNTS = (128, 256, 512)
KIB = 1024
MIB = KIB**2
TOKEN_EXPERT_KIB = 7
SEED = 0
GROUP_COUNT = 32


def alltoall_peer_bytes(case_id: int) -> int:
    return (16, 8, 2)[case_id - 4] * MIB // (CARD_COUNT // GROUP_COUNT - 1)


def upstream_alltoall(case_id: int, ub_tools: Path, output: Path) -> None:
    # Upstream allocates one block for each rank, including the local rank.
    size = alltoall_peer_bytes(case_id) * CARD_COUNT
    upstream_output = output.parent / f"upstream-{case_id:02d}"
    subprocess.run([
        sys.executable, str(ub_tools), "traffic", "alltoall",
        "--host-count", str(CARD_COUNT), "--data-size", f"{size}B",
        "--algorithm", "pairwise", "--peers-per-phase", str(CARD_COUNT - 1),
        "--group-layout", "contiguous", "--output-dir", str(upstream_output),
    ], check=True)
    with (upstream_output / "traffic.csv").open(newline="") as stream:
        rows = csv.reader(stream)
        upstream_columns = (TRAFFIC_COLUMNS[0], "sourceNodeId", "destNodeId", *TRAFFIC_COLUMNS[3:])
        if tuple(next(rows, ())) not in (TRAFFIC_COLUMNS, upstream_columns):
            raise ValueError("ub_tools.py emitted an unexpected traffic.csv header")
        grouped = (row for row in rows if int(row[1]) % GROUP_COUNT == int(row[2]) % GROUP_COUNT)
        write_csv(output, TRAFFIC_COLUMNS, ((i, *row[1:]) for i, row in enumerate(grouped)))


def traffic_rows(case_id: int):
    if case_id <= 3:
        size_kib = (64, 20, 1)[case_id - 1] * KIB
        yield from generate_pair(CARD_COUNT, size_kib, SEED)["rows"]
    elif case_id <= 6:
        # Offline reproduction of ub_tools pairwise with all remote peers in phase 0.
        size = alltoall_peer_bytes(case_id)
        for offset in range(GROUP_COUNT, CARD_COUNT, GROUP_COUNT):
            for source in range(CARD_COUNT):
                task_id = (offset // GROUP_COUNT - 1) * CARD_COUNT + source
                yield task_id, source, (source + offset) % CARD_COUNT, size, "URMA_WRITE", 7, "0ns", 0, ""
    elif case_id <= 15:
        batch_index, ep_index = divmod(case_id - 7, len(EP_COUNTS))
        batch = (64, 128, 256)[batch_index] * KIB
        # Preserve the original weighted splits and random destinations.
        divisor = 128 if case_id == 15 else 64
        result = generate_race1(CARD_COUNT, EP_COUNTS[ep_index], TOP_K, batch, TOKEN_EXPERT_KIB, SEED)
        for task, src, dst, size, *fields in result["rows"]:
            yield task, src, dst, max(1, size // divisor), *fields
    elif case_id <= 24:
        batch_index, ep_index = divmod(case_id - 16, len(EP_COUNTS))
        batch = (256, 128, 64)[batch_index]
        result = generate_race0(CARD_COUNT, EP_COUNTS[ep_index], TOP_K, batch, TOKEN_EXPERT_KIB, SEED)
        totals = Counter()
        for _, src, dst, size, *_ in result["rows"]:
            totals[src, dst] += size
        for task, ((src, dst), size) in enumerate(totals.items()):
            yield task, src, dst, size, "URMA_WRITE", 7, "0ns", 0, ""
    else:
        variant = (case_id - 25) % 3
        kv_kib = (4 * KIB, KIB, 16)[variant]
        generate, batch = (generate_race1, 64 * KIB) if case_id <= 27 else (generate_race0, 256)
        result = generate(CARD_COUNT, 256, TOP_K, batch, TOKEN_EXPERT_KIB, variant + 1,
                          enable_pair_traffic=True, pair_datasize_kb=kv_kib, pair_dst_num=KV_FANOUT,
                          **({"token_limit": 32} if case_id >= 28 else {}))
        rows = result["rows"]
        pair_count = result["pair_count"]
        moe_count = len(rows) - pair_count
        # KV is a read in the benchmark. Low IDs fit the MEM protocol's 16-bit task field.
        for task_id, row in enumerate(rows[moe_count:]):
            source, destination, size = row[1:4]
            yield task_id, source, destination, size, "MEM_LOAD", 1, "0ns", 0, ""
        for task_id, row in enumerate(rows[:moe_count], pair_count):
            size = max(1, row[3] // 64) if case_id <= 27 else row[3]
            yield task_id, row[1], row[2], size, *row[4:]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=CATALOG,
                        help="case tree to populate (defaults to the tracked case tree)")
    parser.add_argument("--case", action="append", type=int, choices=range(1, 31),
                        metavar="ID", help="generate this case ID, repeatable (default all)")
    parser.add_argument("--ub-tools", type=Path, metavar="UB_TOOLS_PY",
                        help="use this upstream ub_tools.py for All-to-All cases 04–06")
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
                if 4 <= case_id <= 6 and args.ub_tools:
                    upstream_alltoall(case_id, args.ub_tools.resolve(), traffic)
                else:
                    write_csv(traffic, TRAFFIC_COLUMNS, traffic_rows(case_id))
                # Retain the same provisioned channels as the benchmark runs.
                full_mesh = CARD_COUNT if 4 <= case_id <= 6 else 256 if case_id >= 28 else None
                import_shared(case, topology.resolve(), traffic, full_mesh=full_mesh)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(2, f"{parser.prog}: {error}\n")


if __name__ == "__main__":
    main()
