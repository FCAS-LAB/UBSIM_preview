#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SUPPORT_ROOT="$ROOT/../common"
OUTPUT_NAME="allgather"
source "$SUPPORT_ROOT/build_collective.sh"
