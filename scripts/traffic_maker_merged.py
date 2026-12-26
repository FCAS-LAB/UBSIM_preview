#!/usr/bin/env python3
"""Unified traffic generator with selectable mode.

Use --mode to pick which original traffic maker runs:

    alltoallv_pertoken
           MoE allnodes, one topk re-sampled per datasize chunk
           (behavior of alltoallv_maker_race0.py)
    alltoallv
           MoE expert nodes, per-node payload split into topk parts
           (behavior of alltoallv_maker_race1.py)
    pair   Plain one-to-many sender/receiver traffic
           (behavior of pair_send_recv_maker.py, extended with --pair-dst-num)

Pair traffic semantics (shared by all modes where it applies):
    - Nodes are split in the middle; the first half are senders and the rest
      are receivers.
    - Each sender randomly picks `--pair-dst-num` *distinct* destinations
      (sampled without replacement per sender). Different senders sample
      independently, so a receiver may still be selected by multiple senders.
    - The per-sender pair payload is split evenly across the selected
      destinations; any indivisible remainder bytes are handed out one-by-one
      to the first destinations so the shares sum back to the total.
    - `--pair-dst-num 1` gives one-to-one traffic. In `pair` mode it keeps the
      original distinct-receiver matching of pair_send_recv_maker.py.

Output columns:
    taskId,sourceNode,destNode,dataSize(Byte),opType,priority,delay,phaseId,dependOnPhases

Examples:
    python3 scratch/ns-3-ub-tools/traffic_maker/traffic_maker_merged.py \
      --mode alltoallv_pertoken --node-num 32 --experts 256 --topk 8 --batchsize 64 \
      --datasize 7.5 --enable-pair-traffic --pair-datasize 16 \
      --pair-dst-num 4 --output traffic.csv --seed 0

    python3 scratch/ns-3-ub-tools/traffic_maker/traffic_maker_merged.py \
      --mode alltoallv --node-num 512 --experts 256 --topk 8 --batchsize 256 \
      --datasize 7 --enable-pair-traffic --pair-datasize 16 \
      --pair-dst-num 4 --output traffic.csv --seed 0

    python3 scratch/ns-3-ub-tools/traffic_maker/traffic_maker_merged.py \
      --mode pair --node-num 32 --datasize 7.5 --pair-dst-num 4 \
      --output traffic.csv --seed 0
"""

import argparse
import csv
import random
import sys

HEADER = [
    "taskId",
    "sourceNode",
    "destNode",
    "dataSize(Byte)",
    "opType",
    "priority",
    "delay",
    "phaseId",
    "dependOnPhases",
]

MODE_DEFAULT_OUTPUT = {
    "alltoallv_pertoken": "traffic_moe_allnodes_2.csv",
    "alltoallv": "traffic_moe_allnodes_3.csv",
    "pair": "traffic_pair_send_recv.csv",
}


def positive_int(value: str) -> int:
    try:
        parsed = int(value)
    except ValueError:
        raise argparse.ArgumentTypeError(f"not an integer: {value}")
    if parsed <= 0:
        raise argparse.ArgumentTypeError(f"must be > 0: {value}")
    return parsed


def positive_float(value: str) -> float:
    try:
        parsed = float(value)
    except ValueError:
        raise argparse.ArgumentTypeError(f"not a number: {value}")
    if parsed <= 0:
        raise argparse.ArgumentTypeError(f"must be > 0: {value}")
    return parsed


def non_negative_int(value: str) -> int:
    try:
        parsed = int(value)
    except ValueError:
        raise argparse.ArgumentTypeError(f"not an integer: {value}")
    if parsed < 0:
        raise argparse.ArgumentTypeError(f"must be >= 0: {value}")
    return parsed


def build_expert_map(experts: int, node_num: int):
    """Deploy `experts` experts over `node_num` nodes.

    - experts < node_num: deploy exactly one expert on each of the first
      `experts` nodes (node 0..experts-1); all remaining nodes host no expert.
    - experts >= node_num: spread experts evenly over all nodes. Remainder
      experts go one-by-one to the first nodes, so per-node counts differ by
      at most one.

    Returns (base, remainder, {node_id: [expert_id, ...]}).
    """
    expert_map = {node_id: [] for node_id in range(node_num)}

    if experts < node_num:
        for expert in range(experts):
            expert_map[expert].append(expert)
        return 0, experts, expert_map

    base, remainder = divmod(experts, node_num)
    next_expert = 0
    for node_id in range(node_num):
        count = base + (1 if node_id < remainder else 0)
        expert_map[node_id] = list(range(next_expert, next_expert + count))
        next_expert += count
    return base, remainder, expert_map


def split_nodes(node_num: int):
    """Split nodes in the middle into (senders, receivers)."""
    if node_num < 2:
        raise ValueError(f"node-num ({node_num}) must be >= 2")
    n_senders = node_num // 2
    senders = list(range(n_senders))
    receivers = list(range(n_senders, node_num))
    return senders, receivers


def split_even(total_bytes: int, parts: int):
    """Split `total_bytes` evenly into positive integer shares.

    Remainder bytes are handed out one-by-one to the first parts, so the shares
    always sum back to `total_bytes`. Zero shares are dropped.
    """
    if parts <= 0:
        raise ValueError(f"parts ({parts}) must be > 0")
    base_share, rem = divmod(total_bytes, parts)
    shares = [base_share + (1 if i < rem else 0) for i in range(parts)]
    shares = [share for share in shares if share > 0]
    if not shares:
        raise ValueError(
            f"payload ({total_bytes} Byte) is smaller than parts ({parts}); "
            f"cannot split into positive shares"
        )
    return shares


def split_bytes(rng, total_bytes: int, parts: int):
    """Randomly split `total_bytes` into `parts` positive integers summing to it."""
    if parts <= 0:
        raise ValueError(f"parts ({parts}) must be > 0")
    if total_bytes < parts:
        raise ValueError(
            f"total payload ({total_bytes} Byte) is smaller than topk ({parts}); "
            f"cannot split into positive parts"
        )
    if parts == 1:
        return [total_bytes]

    cuts = sorted(rng.sample(range(1, total_bytes), parts - 1))
    bounds = [0] + cuts + [total_bytes]
    return [bounds[i + 1] - bounds[i] for i in range(parts)]


def append_pair_rows(rows, rng, node_num: int, task_bytes: int, dst_num: int = 1):
    """Append one-to-many sender/receiver flows.

    Every sender randomly picks `dst_num` *distinct* destinations from the
    receiver half (no repeats for the same sender). Different senders sample
    independently, so a receiver may still be selected by multiple senders.
    The sender payload is split evenly across the selected destinations.

    Returns the number of rows appended.
    """
    senders, receivers = split_nodes(node_num)
    shares = split_even(task_bytes, dst_num)
    if len(shares) > len(receivers):
        raise ValueError(
            f"pair dst_num ({len(shares)}) cannot exceed receiver count "
            f"({len(receivers)}) because a sender must pick distinct receivers"
        )

    start = len(rows)
    next_task_id = start
    for src_node in senders:
        dest_nodes = rng.sample(receivers, len(shares))
        for dest_node, share in zip(dest_nodes, shares):
            rows.append(
                [
                    next_task_id,
                    src_node,
                    dest_node,
                    share,
                    "URMA_WRITE",
                    7,
                    "0ns",
                    0,
                    "",
                ]
            )
            next_task_id += 1
    return len(rows) - start


def generate_race0(
    node_num: int,
    experts: int,
    topk: int,
    batchsize: int,
    datasize_kb: float,
    seed: int,
    enable_pair_traffic: bool = False,
    pair_datasize_kb=None,
    pair_dst_num: int = 1,
    *,
    token_limit: int | None = None,
):
    if topk > experts:
        raise ValueError(f"topk ({topk}) cannot exceed expert count ({experts})")
    if enable_pair_traffic and node_num < 2:
        raise ValueError(f"node-num ({node_num}) must be >= 2 for pair traffic")

    base, remainder, expert_map = build_expert_map(experts, node_num)
    expert_to_node = {
        expert: node_id
        for node_id, node_experts in expert_map.items()
        for expert in node_experts
    }
    if experts < node_num:
        print(
            f"[info] experts ({experts}) < nodes ({node_num}); deployed one expert "
            f"on each of nodes 0..{experts - 1}, the remaining {node_num - experts} "
            f"node(s) host no expert and are never selected as destinations",
            file=sys.stderr,
        )
    elif remainder:
        print(
            f"[warn] experts ({experts}) not divisible by nodes ({node_num}); "
            f"{remainder} node(s) get one extra expert",
            file=sys.stderr,
        )

    sender_nodes = [node_id for node_id in range(node_num) if expert_map[node_id]]
    if not sender_nodes:
        raise ValueError("no node hosts any expert; cannot generate MoE traffic")

    task_bytes = int(round(datasize_kb * 1024))

    rng = random.Random(seed)
    rows = []
    task_id = 0
    skipped_self = 0
    for src_node in sender_nodes:
        for token in range(batchsize):
            selected_experts = rng.sample(range(experts), topk)
            # Consume the original random sequence for later senders and KV targets.
            if token_limit is not None and token >= token_limit:
                continue
            for expert in selected_experts:
                dest_node = expert_to_node[expert]
                if dest_node == src_node:
                    skipped_self += 1
                    continue
                rows.append(
                    [
                        task_id,
                        src_node,
                        dest_node,
                        task_bytes,
                        "URMA_WRITE",
                        7,
                        "0ns",
                        0,
                        "",
                    ]
                )
                task_id += 1

    if skipped_self:
        print(
            f"[warn] skipped {skipped_self} same-node task(s) (destNode == sourceNode)",
            file=sys.stderr,
        )

    pair_count = 0
    pair_task_bytes = 0
    if enable_pair_traffic:
        pair_task_bytes = int(
            round((pair_datasize_kb if pair_datasize_kb else datasize_kb) * 1024)
        )
        pair_count = append_pair_rows(
            rows, rng, node_num, pair_task_bytes, pair_dst_num
        )
        print(
            f"[info] appended {pair_count} pair flow row(s) "
            f"(senders 0..{node_num // 2 - 1} -> {pair_dst_num} distinct random "
            f"receiver(s) each, different senders may share receivers, "
            f"task={pair_task_bytes} Byte split evenly)",
            file=sys.stderr,
        )

    return {
        "rows": rows,
        "task_bytes": task_bytes,
        "base": base,
        "remainder": remainder,
        "sender_nodes": sender_nodes,
        "pair_count": pair_count,
        "pair_task_bytes": pair_task_bytes,
    }


def generate_race1(
    node_num: int,
    experts: int,
    topk: int,
    batchsize: int,
    datasize_kb: float,
    seed: int,
    enable_pair_traffic: bool = False,
    pair_datasize_kb=None,
    pair_dst_num: int = 1,
):
    if enable_pair_traffic and node_num < 2:
        raise ValueError(f"node-num ({node_num}) must be >= 2 for pair traffic")

    base, remainder, expert_map = build_expert_map(experts, node_num)
    if experts < node_num:
        print(
            f"[info] experts ({experts}) < nodes ({node_num}); deployed one expert "
            f"on each of nodes 0..{experts - 1}, the remaining {node_num - experts} "
            f"node(s) host no expert and never send MoE traffic",
            file=sys.stderr,
        )
    elif remainder:
        print(
            f"[warn] experts ({experts}) not divisible by nodes ({node_num}); "
            f"{remainder} node(s) get one extra expert",
            file=sys.stderr,
        )

    sender_nodes = [node_id for node_id in range(node_num) if expert_map[node_id]]
    if not sender_nodes:
        raise ValueError("no node hosts any expert; cannot generate MoE traffic")
    if topk > len(sender_nodes):
        raise ValueError(
            f"topk ({topk}) cannot exceed the number of expert-hosting nodes "
            f"({len(sender_nodes)})"
        )

    task_bytes = int(round(datasize_kb * 1024))
    total_bytes = batchsize * task_bytes * topk

    rng = random.Random(seed)
    rows = []
    task_id = 0
    local_parts = 0
    for src_node in sender_nodes:
        dest_nodes = rng.sample(sender_nodes, topk)
        part_bytes = split_bytes(rng, total_bytes, topk)
        for dest_node, size_bytes in zip(dest_nodes, part_bytes):
            if dest_node == src_node:
                local_parts += 1
                continue
            rows.append(
                [
                    task_id,
                    src_node,
                    dest_node,
                    size_bytes,
                    "URMA_WRITE",
                    7,
                    "0ns",
                    0,
                    "",
                ]
            )
            task_id += 1

    if local_parts:
        print(
            f"[info] {local_parts} part(s) selected the source node and stayed "
            f"local (not written as traffic)",
            file=sys.stderr,
        )

    pair_count = 0
    pair_task_bytes = 0
    if enable_pair_traffic:
        pair_task_bytes = int(
            round((pair_datasize_kb if pair_datasize_kb else datasize_kb) * 1024)
        )
        pair_count = append_pair_rows(
            rows, rng, node_num, pair_task_bytes, pair_dst_num
        )
        print(
            f"[info] appended {pair_count} pair flow row(s) "
            f"(senders 0..{node_num // 2 - 1} -> {pair_dst_num} distinct random "
            f"receiver(s) each, different senders may share receivers, "
            f"task={pair_task_bytes} Byte split evenly)",
            file=sys.stderr,
        )

    return {
        "rows": rows,
        "task_bytes": task_bytes,
        "base": base,
        "remainder": remainder,
        "sender_nodes": sender_nodes,
        "total_bytes": total_bytes,
        "pair_count": pair_count,
        "pair_task_bytes": pair_task_bytes,
    }


def generate_pair(
    node_num: int,
    datasize_kb: float,
    seed: int,
    dst_num: int = 1,
):
    senders, receivers = split_nodes(node_num)
    task_bytes = int(round(datasize_kb * 1024))
    rng = random.Random(seed)
    rows = []

    if dst_num == 1:
        if len(receivers) < len(senders):
            raise ValueError(
                f"receiver count ({len(receivers)}) is smaller than sender count "
                f"({len(senders)}); cannot bind one-to-one"
            )
        bound_receivers = rng.sample(receivers, len(senders))
        for task_id, (src_node, dest_node) in enumerate(
            zip(senders, bound_receivers)
        ):
            rows.append(
                [
                    task_id,
                    src_node,
                    dest_node,
                    task_bytes,
                    "URMA_WRITE",
                    7,
                    "0ns",
                    0,
                    "",
                ]
            )
    else:
        shares = split_even(task_bytes, dst_num)
        if len(shares) > len(receivers):
            raise ValueError(
                f"pair dst_num ({len(shares)}) cannot exceed receiver count "
                f"({len(receivers)}) because a sender must pick distinct receivers"
            )
        task_id = 0
        for src_node in senders:
            dest_nodes = rng.sample(receivers, len(shares))
            for dest_node, share in zip(dest_nodes, shares):
                rows.append(
                    [
                        task_id,
                        src_node,
                        dest_node,
                        share,
                        "URMA_WRITE",
                        7,
                        "0ns",
                        0,
                        "",
                    ]
                )
                task_id += 1

    return {
        "rows": rows,
        "task_bytes": task_bytes,
        "senders": senders,
        "receivers": receivers,
    }


def main() -> int:
    parser = argparse.ArgumentParser(
        description=(
            "Unified traffic generator; choose the original maker with --mode "
            "(alltoallv_pertoken = MoE per-chunk topk, "
            "alltoallv = MoE split payload, pair = plain pair traffic)"
        ),
        formatter_class=argparse.ArgumentDefaultsHelpFormatter,
    )
    parser.add_argument("--mode", choices=["alltoallv_pertoken", "alltoallv", "pair"],
                        required=True,
                        help="which traffic generator to run")
    parser.add_argument("--node-num", type=positive_int, required=True,
                        help="total node count")
    parser.add_argument("--experts", type=positive_int, default=None,
                        help="total MoE expert count (required for alltoallv/alltoallv_pertoken)")
    parser.add_argument("--topk", type=positive_int, default=None,
                        help="topk (required for alltoallv/alltoallv_pertoken)")
    parser.add_argument("--batchsize", type=positive_int, default=None,
                        help="batchsize (required for alltoallv/alltoallv_pertoken)")
    parser.add_argument("--datasize", type=positive_float, required=True,
                        help="chunk size in KB (float allowed); in pair mode this "
                             "is the per-sender payload before splitting")
    parser.add_argument("--enable-pair-traffic", action="store_true",
                        help="alltoallv/alltoallv_pertoken only: also append pair flows")
    parser.add_argument("--pair-datasize", type=positive_float, default=None,
                        help="alltoallv/alltoallv_pertoken only: pair payload per sender in KB "
                             "before splitting (default: same as --datasize)")
    parser.add_argument("--pair-dst-num", type=positive_int, default=1,
                        help="number of distinct destinations each pair sender "
                             "picks (sampled without replacement per sender; "
                             "different senders may share receivers); the "
                             "payload is split evenly across them "
                             "(default: 1 = one-to-one)")
    parser.add_argument("--output", default=None,
                        help="output CSV path (default: mode-specific original name)")
    parser.add_argument("--seed", type=non_negative_int, default=0,
                        help="random seed")
    args = parser.parse_args()

    if args.mode in ("alltoallv_pertoken", "alltoallv"):
        missing = [
            name for name, value in (
                ("--experts", args.experts),
                ("--topk", args.topk),
                ("--batchsize", args.batchsize),
            ) if value is None
        ]
        if missing:
            parser.error(
                f"--mode {args.mode} requires {', '.join(missing)}"
            )

    output = args.output or MODE_DEFAULT_OUTPUT[args.mode]

    try:
        if args.mode == "alltoallv_pertoken":
            result = generate_race0(
                node_num=args.node_num,
                experts=args.experts,
                topk=args.topk,
                batchsize=args.batchsize,
                datasize_kb=args.datasize,
                seed=args.seed,
                enable_pair_traffic=args.enable_pair_traffic,
                pair_datasize_kb=args.pair_datasize,
                pair_dst_num=args.pair_dst_num,
            )
        elif args.mode == "alltoallv":
            result = generate_race1(
                node_num=args.node_num,
                experts=args.experts,
                topk=args.topk,
                batchsize=args.batchsize,
                datasize_kb=args.datasize,
                seed=args.seed,
                enable_pair_traffic=args.enable_pair_traffic,
                pair_datasize_kb=args.pair_datasize,
                pair_dst_num=args.pair_dst_num,
            )
        else:
            result = generate_pair(
                node_num=args.node_num,
                datasize_kb=args.datasize,
                seed=args.seed,
                dst_num=args.pair_dst_num,
            )
    except ValueError as exc:
        parser.error(str(exc))

    rows = result["rows"]
    with open(output, "w", newline="") as fp:
        writer = csv.writer(fp)
        writer.writerow(HEADER)
        writer.writerows(rows)

    if args.mode == "pair":
        senders = result["senders"]
        receivers = result["receivers"]
        if len(receivers) > len(senders):
            print(
                f"[info] odd node count ({args.node_num}); receiver half has "
                f"{len(receivers)} node(s), "
                f"{len(receivers) - len(senders)} idle",
                file=sys.stderr,
            )
        print(
            f"wrote {len(rows)} tasks to {output} "
            f"(mode=pair, nodes={args.node_num}, senders={len(senders)} "
            f"[{senders[0]}..{senders[-1]}], receivers={len(receivers)} "
            f"[{receivers[0]}..{receivers[-1]}], dst_num={args.pair_dst_num}, "
            f"task={result['task_bytes']} Byte)"
        )
        return 0

    if args.experts < args.node_num:
        deploy_desc = f"deployed_nodes={args.experts}, experts/node=1"
    else:
        deploy_desc = (
            f"experts/node~{result['base']}"
            f"{'+1' if result['remainder'] else ''}"
        )

    pair_desc = (
        f", pair_rows={result['pair_count']}, "
        f"pair_dst_num={args.pair_dst_num}, "
        f"pair_task={result['pair_task_bytes']} Byte (split)"
        if args.enable_pair_traffic
        else ", pair_flows=off"
    )

    if args.mode == "alltoallv_pertoken":
        print(
            f"wrote {len(rows)} tasks to {output} "
            f"(mode=alltoallv_pertoken, nodes={args.node_num}, experts={args.experts}, "
            f"{deploy_desc}, moe_senders={len(result['sender_nodes'])}, "
            f"topk={args.topk}, sends/node={args.batchsize}, "
            f"task={result['task_bytes']} Byte{pair_desc})"
        )
    else:
        print(
            f"wrote {len(rows)} tasks to {output} "
            f"(mode=alltoallv, nodes={args.node_num}, experts={args.experts}, "
            f"{deploy_desc}, moe_senders={len(result['sender_nodes'])}, "
            f"topk={args.topk}, total/sender={result['total_bytes']} Byte, "
            f"task={result['task_bytes']} Byte{pair_desc})"
        )
    return 0


if __name__ == "__main__":
    sys.exit(main())
