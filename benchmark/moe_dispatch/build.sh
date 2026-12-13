#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_ROOT="${MOE_DISPATCH_BUILD_ROOT:-}"
SOURCE="$ROOT/src/ubsim_dispatch_h2.c"
BUILD_LABEL="MOE_DISPATCH_SCALE_BUILD"
benchmark_flags=(-DMOE_PAIR_LAYOUT)
phase_profile_flags=()
if [[ "${MOE_PROFILE_PHASES:-0}" == "1" ]]; then
    phase_profile_flags=(-DMOE_PROFILE_PHASES)
fi
source "$ROOT/../common/build_moe.sh"
