#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
BUILD_ROOT="${COLLECTIVE_BUILD_ROOT:-$ROOT/build_collective}"
SIGNAL_MODE="${COLLECTIVE_SIGNAL_MODE:-doorbell}"
PAGE_SIZE_OVERRIDE="${PAGE_SIZE_OVERRIDE:-${COLLECTIVE_MAILBOX_PAGE_SIZE:-}}"
SKIP_SELFTEST="${SKIP_SELFTEST:-0}"
signal_flags=()
if [[ "${COLLECTIVE_TRACE_PHASES:-0}" == "1" ]]; then
    signal_flags+=( -DCOLLECTIVE_TRACE_PHASES )
fi

ubsim_flags=()

read -r -a hosts_list <<< "$HOSTS_LIST"

common_flags=(
    -O2 -ffp-contract=off -ffreestanding -fno-builtin
    -fno-pie -fno-tree-vectorize -fno-lto
    -fno-stack-protector -fno-asynchronous-unwind-tables -fno-unwind-tables
    -I"$ROOT/src"
)

for op in allgather allreduce alltoall
do
    case "$op" in
        allgather) define=COLLECTIVE_ALLGATHER ;;
        allreduce) define=COLLECTIVE_ALLREDUCE ;;
        alltoall) define=COLLECTIVE_ALLTOALL ;;
    esac
    for hosts in "${hosts_list[@]}"
    do
        if (( hosts < 2 || (hosts & (hosts - 1)) != 0 )); then
            echo "hosts must be a power of two >= 2: $hosts" >&2
            exit 2
        fi
        required_page_size=$(( 0x800 + (hosts - 1) * 64 ))
        page_size=0x1000
        while (( page_size < required_page_size )); do
            page_size=$((page_size * 2))
        done
        if [[ -n "$PAGE_SIZE_OVERRIDE" ]]; then
            page_size=$((PAGE_SIZE_OVERRIDE))
        fi
        if (( page_size < required_page_size || (page_size & (page_size - 1)) != 0 )); then
            echo "COLLECTIVE_MAILBOX_PAGE_SIZE is too small for H$hosts: $page_size" >&2
            exit 2
        fi
        mailbox_size=$((hosts * hosts * page_size))
        mailbox_end=$((0x70000000 + mailbox_size + page_size))
        event_alias=0x71000000
        if (( event_alias < mailbox_end )); then
            event_alias=$(( (mailbox_end + page_size - 1) & ~(page_size - 1) ))
        fi
        common_out="$BUILD_ROOT/common/$op/h${hosts}"
        ubsim_out="$BUILD_ROOT/ubsim/$op/h${hosts}_pair"
        mkdir -p "$common_out" "$ubsim_out"

        gcc "${common_flags[@]}" "${signal_flags[@]}" \
            -D"$define" -DTOTAL_SHARDS="$hosts" \
            -DCOLLECTIVE_MAILBOX_PAGE_SIZE="$page_size" \
            -DCOLLECTIVE_EVENT_ALIAS_VADDR="$event_alias" \
            -c "$ROOT/src/collective_kernel.c" -o "$common_out/kernel.o"
        objdump -dr "$common_out/kernel.o" > "$common_out/kernel.disassembly.txt"
        sha256sum "$common_out/kernel.o" > "$common_out/kernel.sha256"

        for ((rank=0; rank<hosts; ++rank))
        do
            gcc "${common_flags[@]}" "${signal_flags[@]}" "${ubsim_flags[@]}" \
                -static -nostdlib -nostartfiles \
                -nodefaultlibs -no-pie -Wl,-e,_start -Wl,--build-id=none \
                -D"$define" -DTOTAL_SHARDS="$hosts" \
                -DCOLLECTIVE_MAILBOX_PAGE_SIZE="$page_size" \
                -DCOLLECTIVE_EVENT_ALIAS_VADDR="$event_alias" \
                -DDEFAULT_SHARD_ID="$rank" \
                "$ROOT/src/ubsim_collective.c" "$common_out/kernel.o" \
                -o "$ubsim_out/ubsim_rank${rank}"

        done

        if [[ "$SKIP_SELFTEST" != "1" ]]; then
        gcc "${common_flags[@]}" "${signal_flags[@]}" "${ubsim_flags[@]}" \
            -static -nostdlib -nostartfiles \
            -nodefaultlibs -no-pie -Wl,-e,_start -Wl,--build-id=none \
            -D"$define" -DTOTAL_SHARDS="$hosts" -DBENCH_SELFTEST \
            -DCOLLECTIVE_MAILBOX_PAGE_SIZE="$page_size" \
            -DCOLLECTIVE_EVENT_ALIAS_VADDR="$event_alias" \
            "$ROOT/src/ubsim_collective.c" "$common_out/kernel.o" \
            -o "$ubsim_out/selftest"
        "$ubsim_out/selftest" > "$ubsim_out/selftest.txt"
        fi

        sha256sum "$ubsim_out"/ubsim_rank* > "$ubsim_out/sha256.txt"
    done
done
