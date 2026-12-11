#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
UBSIM_ROOT="${UBSIM_BASELINE:-$(cd "$ROOT/.." && pwd)}"
OUTPUT="${RAMULATOR_RETRY_FIX_OUT:-$ROOT/runtime/ramulator2_adapter.retry-fix}"

mkdir -p "$(dirname "$OUTPUT")"
c++ -O3 -DNDEBUG -fPIE -std=c++2a \
    -DFMT_LOCALE -DFMT_SHARED -DSPDLOG_COMPILED_LIB \
    -DSPDLOG_FMT_EXTERNAL -DSPDLOG_SHARED_LIB \
    -I"$UBSIM_ROOT/sims/ramulator2/src/ubsim" \
    -I"$UBSIM_ROOT/sims/ramulator2/src" \
    -isystem "$UBSIM_ROOT/sims/ramulator2" \
    -isystem "$UBSIM_ROOT/sims/common" \
    -isystem "$UBSIM_ROOT/src" \
    "$ROOT/runtime/ramulator2_adapter.retry-fix.cc" \
    "$UBSIM_ROOT/sims/ramulator2/libramulator.so" \
    "$UBSIM_ROOT/bin/libubsim.a" \
    -L"${UBSIM_ROOT}/lib" \
    -lspdlog -lfmt -lpthread -lyaml-cpp -lzmq \
    -o "$OUTPUT"
chmod +x "$OUTPUT"
echo "RAMULATOR_RETRY_FIX_BUILD=PASS output=$OUTPUT"
