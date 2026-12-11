#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
PY39_ROOT="${COLLECTIVE_PY39_ROOT:-$ROOT/runtime/py39}"
export PYTHONHOME="$PY39_ROOT"
export PYTHONPATH="$PY39_ROOT/lib/python3.9:$PY39_ROOT/lib/python3.9/lib-dynload:$PY39_ROOT/lib/python3.9/site-packages${PYTHONPATH:+:$PYTHONPATH}"
exec /home/chenyk/benchmark_migration/moe_dispatch_doorbell_h2_20260828/gem5/build/X86/gem5.opt "$@"
