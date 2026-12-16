/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 *
 * int16 matmul on HLX: out[m][n] = sum_k a[m][k] * b[k][n].  A row of the
 * output is a vector of 1024 columns, built as the sum over k of the vector
 * b[k][] times the scalar a[m][k].
 */

#include <stdint.h>
#include "bench_common.h"
#include "hlx_math.h"

#define M 16u
#define K 32u
#define SHIFT 8

HLX_KERNEL static void hlx_matmul_i16(const int16_t *a, const int16_t *b,
                                      int16_t *out)
{
    const hlx_v *bv = (const hlx_v *)b;
    hlx_v *dst = (hlx_v *)out;

    for (uint32_t m = 0; m < M; m++) {
        hlx_vp acc = Q6_LWw_mpy_LhRh(bv[0], a[m * K]);
        for (uint32_t k = 1; k < K; k++) {
            acc = Q6_LWw_mpyacc_LhRh(acc, bv[k], a[m * K + k]);
        }
        dst[m] = Q6_Lh_shr_LWwRh_rnd_sat(acc, SHIFT);
    }
}

int main(int argc, char **argv)
{
    long iters = bench_parse_n(argc, argv);
    bench_rng_t rng;
    bench_rng_seed(&rng, 0x2a1au);

    hlx_init();
    int16_t *a = hlx_alloc(M * K * sizeof(int16_t));
    int16_t *b = hlx_alloc(K * HLX_VEC_BYTES);
    int16_t *out = hlx_alloc(M * HLX_VEC_BYTES);
    if (!a || !b || !out) {
        return bench_report("bench_matmul_hlx_i16", 0);
    }
    for (uint32_t i = 0; i < M * K; i++) {
        a[i] = (int16_t)(bench_rng_next(&rng) % 401) - 200;
    }
    for (uint32_t i = 0; i < K * HLX_LANES; i++) {
        b[i] = (int16_t)(bench_rng_next(&rng) % 401) - 200;
    }

    for (long it = 0; it < iters; it++) {
        hlx_matmul_i16(a, b, out);
    }

    int ok = 1;
    for (uint32_t m = 0; m < M && ok; m++) {
        for (uint32_t n = 0; n < HLX_LANES && ok; n++) {
            int32_t acc = 0;
            for (uint32_t k = 0; k < K; k++) {
                acc += a[m * K + k] * b[k * HLX_LANES + n];
            }
            ok = out[m * HLX_LANES + n] == shr_rnd_sat(acc, SHIFT);
        }
    }
    return bench_report("bench_matmul_hlx_i16", ok);
}
