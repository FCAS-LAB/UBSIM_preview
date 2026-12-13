#!/usr/bin/env bash
# Sourced by a fixed benchmark build.sh; flags and source are supplied locally.
set -euo pipefail

WORKSPACE="${UBSIM_WORKSPACE:-$HOME/UBSIM_Workspace}"
BENCHMARK_OUTPUT_ROOT="${UBSIM_BENCHMARK_OUTPUT_ROOT:-$WORKSPACE/benchmarks}"
BUILD_ROOT="${BUILD_ROOT:-$BENCHMARK_OUTPUT_ROOT/$(basename "$ROOT")/build}"

HOSTS_LIST="${HOSTS:-${MOE_HOSTS:-2 4 8 16 32 64 128}}"
PAGE_SIZE_OVERRIDE="${MOE_MAILBOX_PAGE_SIZE:-}"
profile_flags=()
if [[ "${MOE_PROFILE:-0}" == "1" ]]; then
    profile_flags=(-DMOE_PROFILE)
fi
profile_flags+=( "${phase_profile_flags[@]}" )
if [[ "${MOE_SIGNAL_MODE:-}" == "record_ready" ]]; then
    profile_flags+=( -DMOE_RECORD_READY_SIGNAL )
fi
if [[ -n "${MOE_PUBLISH_DELAY_CYCLES:-}" ]]; then
    profile_flags+=( -DMOE_PUBLISH_DELAY_CYCLES="${MOE_PUBLISH_DELAY_CYCLES}" )
fi
if [[ "${MOE_GEM5_EXIT:-0}" == "1" ]]; then
    exit_flags=( -DMOE_GEM5_EXIT )
else
    exit_flags=()
fi
read -r -a hosts_list <<< "$HOSTS_LIST"

for hosts in "${hosts_list[@]}"
do
    if (( hosts < 2 || (hosts & (hosts - 1)) != 0 )); then
        echo "hosts must be a power of two >= 2: $hosts" >&2
        exit 2
    fi
    tokens="${MOE_TOKENS:-$((hosts * 4))}"
    experts="${MOE_EXPERTS:-$hosts}"
    page_size=0x1000
    while (( page_size < (8 + 1) * 64 )); do
        page_size=$((page_size * 2))
    done
    if [[ -n "$PAGE_SIZE_OVERRIDE" ]]; then
        page_size=$((PAGE_SIZE_OVERRIDE))
    fi
    if (( page_size < (8 + 1) * 64 || (page_size & (page_size - 1)) != 0 )); then
        echo "MOE_MAILBOX_PAGE_SIZE is too small or not a power of two: $page_size" >&2
        exit 2
    fi
    mailbox_end=$((0x70000000 + hosts * hosts * page_size + page_size))
    event_alias=0x71000000
    if (( event_alias < mailbox_end )); then
        event_alias=$(( (mailbox_end + page_size - 1) & ~(page_size - 1) ))
    fi
    out="$BUILD_ROOT/h${hosts}_pair"
    mkdir -p "$out"
    for ((rank=0; rank<hosts; ++rank))
    do
        gcc -O2 -static -nostdlib -nostartfiles -nodefaultlibs \
            -ffreestanding -fno-builtin -fno-pie -no-pie -fno-tree-vectorize \
            -fno-stack-protector -fno-asynchronous-unwind-tables -fno-unwind-tables \
            -Wl,-e,_start -Wl,--build-id=none -I"$ROOT/src" \
            -I"$ROOT/../common/guest" \
            "${benchmark_flags[@]}" -DTOTAL_SHARDS="$hosts" -DMOE_GLOBAL_TOKENS="$tokens" \
            -DMOE_GLOBAL_EXPERTS="$experts" -DMOE_EVENT_ALIAS_VADDR="$event_alias" \
            -DMOE_MAILBOX_PAGE_SIZE="$page_size" \
            "${profile_flags[@]}" \
            "${exit_flags[@]}" \
            -DDEFAULT_SHARD_ID="$rank" \
            "$SOURCE" -o "$out/ubsim_rank${rank}"
    done

    gcc -O2 -static -nostdlib -nostartfiles -nodefaultlibs \
        -ffreestanding -fno-builtin -fno-pie -no-pie -fno-tree-vectorize \
        -fno-stack-protector -fno-asynchronous-unwind-tables -fno-unwind-tables \
        -Wl,-e,_start -Wl,--build-id=none -I"$ROOT/src" \
        -I"$ROOT/../common/guest" \
        "${benchmark_flags[@]}" -DTOTAL_SHARDS="$hosts" -DMOE_GLOBAL_TOKENS="$tokens" \
        -DMOE_GLOBAL_EXPERTS="$experts" -DMOE_EVENT_ALIAS_VADDR="$event_alias" \
        -DMOE_MAILBOX_PAGE_SIZE="$page_size" \
        "${profile_flags[@]}" \
        -DBENCH_SELFTEST \
        "$SOURCE" -o "$out/selftest"
    "$out/selftest" > "$out/selftest.txt"
    sha256sum "$out"/ubsim_rank* > "$out/sha256.txt"
done

echo "${BUILD_LABEL}=PASS"
