/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 *
 * int16 relu benchmark on HLX: one max(x, 0) per 2KB vector, over data in VTCM.
 */

#include <stdint.h>
#include "bench_common.h"
#include "hlx_math.h"

#define NELEM (64u * HLX_LANES)

HLX_KERNEL static void hlx_relu_i16(const int16_t *in, int16_t *out,
                                    uint32_t n)
{
    const hlx_v zero = HLX_K(0);
    const hlx_v *src = (const hlx_v *)in;
    hlx_v *dst = (hlx_v *)out;

    for (uint32_t i = 0; i < n / HLX_LANES; i++) {
        dst[i] = Q6_Lh_max_LhLh(src[i], zero);
    }
}

int main(int argc, char **argv)
{
    long iters = bench_parse_n(argc, argv);
    bench_rng_t rng;
    bench_rng_seed(&rng, 0x2111u);

    hlx_init();
    int16_t *in = hlx_alloc(NELEM * sizeof(int16_t));
    int16_t *out = hlx_alloc(NELEM * sizeof(int16_t));
    if (!in || !out) {
        return bench_report("bench_relu_hlx_i16", 0);
    }
    for (uint32_t i = 0; i < NELEM; i++) {
        in[i] = (int16_t)bench_rng_next(&rng);
    }

    for (long it = 0; it < iters; it++) {
        hlx_relu_i16(in, out, NELEM);
    }

    int ok = 1;
    for (uint32_t i = 0; i < NELEM && ok; i++) {
        ok = out[i] == (in[i] > 0 ? in[i] : 0);
    }
    return bench_report("bench_relu_hlx_i16", ok);
}
