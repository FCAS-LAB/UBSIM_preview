#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
HOSTS_LIST="${HOSTS:-${COMPUTE_HOSTS:-2 4 8 16 32}}"
SKIP_SELFTEST="${COMPUTE_SKIP_SELFTEST:-0}"
read -r -a hosts_list <<< "$HOSTS_LIST"

COMMON_FLAGS=(
    -O2 -ffp-contract=off -fno-pie -fno-stack-protector
    -fno-asynchronous-unwind-tables -fno-unwind-tables
    -ffreestanding -fno-builtin -fno-lto -I"$ROOT/src"
)

for hosts in "${hosts_list[@]}"; do
    if (( hosts < 2 || (hosts & (hosts - 1)) != 0 )); then
        echo "hosts must be a power of two >= 2: $hosts" >&2
        exit 2
    fi
done

for bench in gemm mlp rmsnorm attention embedding; do
    out="$ROOT/build/$bench"
    mkdir -p "$out"
    gcc "${COMMON_FLAGS[@]}" -c "$ROOT/src/${bench}_kernel.c" -o "$out/kernel.o"

    case "$bench" in
        gemm) define=BENCH_GEMM; label=ALIGNED_GEMM_WEAK32x64x64 ;;
        mlp) define=BENCH_MLP; label=ALIGNED_MLP64x256x64 ;;
        rmsnorm) define=BENCH_RMSNORM; label=ALIGNED_RMSNORM64x4096 ;;
        attention) define=BENCH_ATTENTION; label=ALIGNED_ATTENTION64x64 ;;
        embedding) define=BENCH_EMBEDDING; label=ALIGNED_EMBEDDING2048x64L4096 ;;
    esac

    for hosts in "${hosts_list[@]}"; do
        if [[ "$SKIP_SELFTEST" == "1" ]]; then
            continue
        fi
        selftest="$out/selftest_h${hosts}"
        gcc -O2 -static -nostdlib -nostartfiles -nodefaultlibs \
            -ffreestanding -fno-builtin -fno-pie -no-pie \
            -fno-tree-vectorize -ffp-contract=off -fno-lto \
            -fno-stack-protector -fno-asynchronous-unwind-tables \
            -fno-unwind-tables -Wl,-e,_start -Wl,--build-id=none \
            -I"$ROOT/src" -DTOTAL_SHARDS="$hosts" -DBENCH_SELFTEST \
            -D"$define" "$ROOT/src/ubsim_frontend.c" "$out/kernel.o" \
            -o "$selftest"
        output="$($selftest)"
        printf '%s\n' "$output" | grep -Eq "${label} selftest checksum = [0-9]+$"
        printf 'SELFTEST bench=%s hosts=%s %s\n' "$bench" "$hosts" "$output"
    done

    sha256sum "$out/kernel.o" > "$out/kernel.sha256"
done

cat <<EOF
COMPUTE_WEAK_BUILD=PASS
HOSTS=$HOSTS_LIST
LOCAL_WORK=gemm(rows_per_host=32,N=64,K=64);mlp(tokens_per_host=1,input=64,hidden=256,output=64);rmsnorm(tokens_per_host=64,hidden=4096);attention(queries_per_host=32,kv_length=64,head_dim=64);embedding(lookups_per_host=4096,table=2048x64)
COMMUNICATION=one fixed 64-byte publish slot per shard
EOF
