#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_ROOT="${MOE_COMBINE_BUILD_ROOT:-}"
SOURCE="$ROOT/src/ubsim_combine.c"
BUILD_LABEL="MOE_COMBINE_SCALE_BUILD"
benchmark_flags=()
phase_profile_flags=()
source "$ROOT/../common/build_moe.sh"
