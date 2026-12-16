#!/usr/bin/env bash
#
# Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
#
# SPDX-License-Identifier: BSD-3-Clause-Clear
#
# Cross-compile every qemu_bench/{hvx,hmx}/bench_*.c, by default into a
# statically linked hexagon-unknown-linux-musl binary under qemu_bench/output/.
#
#   TARGET=linux       (default) HEXAGON_CLANG is the open source toolchain
#   TARGET=standalone  Standalone OS, with hexagon-clang from the SDK
#   OUT_DIR, HEXAGON_ARCH (default v73), SDK may also be set.
#   KERNELS="hvx hmx" (default) or "hlx": which directories' benchmarks to
#   build.  The HLX ones need TARGET=standalone and HEXAGON_ARCH=v85 or later.
#
# qhl_hvx sources are compiled directly into each hvx/bench_* binary that
# calls into qhblas_hvx/qhmath_hvx/qhdsp_hvx (from source, not the SDK's
# prebuilt .a, since those were built with a different proprietary
# toolchain -- see the qemu_bench design notes for why).

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BENCH_DIR="$(dirname "$SCRIPT_DIR")"
OUT_DIR="${OUT_DIR:-$BENCH_DIR/output}"
TARGET="${TARGET:-linux}"
ARCH="${HEXAGON_ARCH:-v73}"
SDK_ROOT="${SDK:-/opt/Hexagon_SDK/6.7.0.0}"

case "$TARGET" in
linux)
    CLANG="${HEXAGON_CLANG:-/opt/clang+llvm-20.1.4-cross-hexagon-unknown-linux-musl/x86_64-linux-gnu/bin/clang}"
    TARGET_FLAGS=(--target=hexagon-unknown-linux-musl -static)
    ;;
standalone)
    CLANG="${HEXAGON_CLANG:-$SDK_ROOT/tools/HEXAGON_Tools/21.0.04/Tools/bin/hexagon-clang}"
    TARGET_FLAGS=(-G0)
    ;;
*)
    echo "TARGET must be linux or standalone, not '$TARGET'" >&2
    exit 2
    ;;
esac

SDK="${HEXAGON_QHL_HVX_DIR:-$SDK_ROOT/libs/qhl_hvx}"
QHCOMPLEX_INC="${HEXAGON_QHCOMPLEX_INC:-$SDK_ROOT/libs/qhl/inc/qhcomplex}"

KERNELS="${KERNELS:-hvx hmx}"
COMMON_FLAGS=("${TARGET_FLAGS[@]}" "-m$ARCH" -mhvx -mhvx-length=128B -O2)
HLX_FLAGS=("${TARGET_FLAGS[@]}" "-m$ARCH" -mhlx -O2)
HVX_INC=(-I "$BENCH_DIR/common" -I "$BENCH_DIR/hvx"
         -I "$SDK/inc/qhblas_hvx" -I "$SDK/inc/qhmath_hvx"
         -I "$SDK/inc/qhdsp_hvx" -I "$SDK/inc/qhdsp_hvx/image_processing"
         -I "$SDK/inc/internal" -I "$QHCOMPLEX_INC")
HMX_INC=(-I "$BENCH_DIR/common" -I "$BENCH_DIR/hmx")
HLX_INC=(-I "$BENCH_DIR/common" -I "$BENCH_DIR/hlx")

mkdir -p "$OUT_DIR"

# name -> extra qhl_hvx source files (space-separated), relative to $SDK/src
declare -A QHL_SRCS=(
    [bench_matmul_i8]="qhblas_hvx/qhblas_hvx_matrix_matrix_mpy_ab.c"
    [bench_matmul_fp32]="qhblas_hvx/qhblas_hvx_matrix_matrix_mpy_af.c"
    [bench_matmul_fp16]="qhblas_hvx/qhblas_hvx_matrix_matrix_mpy_ahf.c"
    [bench_conv_i8]="qhdsp_hvx/image_processing/qhdsp_hvx_conv3x3_ab.c"
    [bench_tanh_i8]="qhmath_hvx/qhmath_hvx_tanh_af.c"
    [bench_tanh_fp32]="qhmath_hvx/qhmath_hvx_tanh_af.c"
    [bench_tanh_fp16]="qhmath_hvx/qhmath_hvx_tanh_ahf.c"
    [bench_softmax_i8]="qhblas_hvx/qhblas_hvx_vector_scaling_af.c qhmath_hvx/qhmath_hvx_exp_af.c"
    [bench_softmax_fp32]="qhblas_hvx/qhblas_hvx_f_vector_dot_af.c qhblas_hvx/qhblas_hvx_vector_scaling_af.c qhmath_hvx/qhmath_hvx_exp_af.c"
    [bench_softmax_fp16]="qhblas_hvx/qhblas_hvx_vector_scaling_ahf.c qhmath_hvx/qhmath_hvx_exp_ahf.c"
)

fail=0

build_hvx() {
    local src="$1"
    local name
    name="$(basename "$src" .c)"
    local extra=()
    if [[ -n "${QHL_SRCS[$name]:-}" ]]; then
        for rel in ${QHL_SRCS[$name]}; do
            extra+=("$SDK/src/$rel")
        done
    fi
    echo "building $name"
    if ! "$CLANG" "${COMMON_FLAGS[@]}" "${HVX_INC[@]}" \
            "$src" "$BENCH_DIR/common/scalar_ref.c" "${extra[@]}" \
            -o "$OUT_DIR/$name"; then
        echo "FAILED: $name" >&2
        fail=1
    fi
}

build_hmx() {
    local src="$1"
    local name
    name="$(basename "$src" .c)"
    echo "building $name"
    if ! "$CLANG" "${COMMON_FLAGS[@]}" -fno-builtin -Wno-inline-asm "${HMX_INC[@]}" \
            "$src" \
            -o "$OUT_DIR/$name"; then
        echo "FAILED: $name" >&2
        fail=1
    fi
}

build_hlx() {
    local src="$1"
    local name
    name="$(basename "$src" .c)"
    echo "building $name"
    if ! "$CLANG" "${HLX_FLAGS[@]}" "${HLX_INC[@]}" "$src" \
            -o "$OUT_DIR/$name"; then
        echo "FAILED: $name" >&2
        fail=1
    fi
}

for kind in $KERNELS; do
    for src in "$BENCH_DIR/$kind"/bench_*.c; do
        "build_$kind" "$src"
    done
done

if [[ "$fail" -ne 0 ]]; then
    echo "one or more benchmarks failed to build" >&2
    exit 1
fi

echo "all benchmarks built into $OUT_DIR"
