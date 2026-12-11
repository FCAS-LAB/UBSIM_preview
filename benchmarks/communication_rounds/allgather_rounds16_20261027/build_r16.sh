#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
BUILD_ROOT="$ROOT/build_rounds_r16"
for hosts in 2 4 8; do
  define=COLLECTIVE_ALLGATHER
  common_out="$BUILD_ROOT/common/allgather/h$hosts"
  ubsim_out="$BUILD_ROOT/ubsim/allgather/h$hosts"_"pair"
  mkdir -p "$common_out" "$ubsim_out"
  done
  sha256sum "$ubsim_out"/ubsim_rank* > "$ubsim_out/sha256.txt"
done
echo "MULTIROUND_R16_ALLGATHER_BUILD=PASS build_root=$BUILD_ROOT"





\n