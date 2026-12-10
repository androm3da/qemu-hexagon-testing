#!/usr/bin/env bash
#
# Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
#
# SPDX-License-Identifier: BSD-3-Clause-Clear
#
# Run every linux-user qemu_bench binary under qemu-hexagon ($QEMU), tabulating wall-clock
# time and PASS/FAIL for each. Usage: run.sh [N]
#
# The HMX benchmarks need a qemu-hexagon that implements HMX.  To compare
# qemu-system-hexagon with hexagon-sim, use scripts/bench.py instead.

set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BENCH_DIR="$(dirname "$SCRIPT_DIR")"
OUT_DIR="$BENCH_DIR/output"

QEMU="${QEMU:-qemu-hexagon}"
N="${1:-100}"

printf "%-28s %-6s %10s\n" "benchmark" "result" "wall(s)"
printf "%-28s %-6s %10s\n" "---------" "------" "-------"

overall=0
for bin in "$OUT_DIR"/bench_*; do
    name="$(basename "$bin")"
    start=$(date +%s.%N)
    if out=$("$QEMU" "$bin" "$N" 2>&1); then
        result="PASS"
    else
        result="FAIL"
        overall=1
    fi
    end=$(date +%s.%N)
    elapsed=$(awk -v s="$start" -v e="$end" 'BEGIN{printf "%.3f", e-s}')
    printf "%-28s %-6s %10s\n" "$name" "$result" "$elapsed"
    if [[ "$result" == "FAIL" ]]; then
        echo "  -> $out"
    fi
done

exit "$overall"
