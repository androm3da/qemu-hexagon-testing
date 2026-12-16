/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 *
 * int16 tanh on HLX, input in Q12 (+-8.0), output in Q15.  With t = 2^-y,
 * y = 2|x| log2(e), tanh(|x|) = (1 - t) / (1 + t), the sign put back at the end.
 * 2^-y is a polynomial and a shift, and the division is the shift-and-subtract
 * kind, since HLX has neither exp nor divide.
 */

#include <stdint.h>
#include "bench_common.h"
#include "hlx_math.h"

#define NELEM (8u * HLX_LANES)
#define LOG2E2_Q13 23638 /* 2 log2(e) in Q13 */

HLX_KERNEL static void hlx_tanh_i16(const int16_t *in, int16_t *out,
                                    uint32_t n)
{
    const hlx_v *src = (const hlx_v *)in;
    hlx_v *dst = (hlx_v *)out;

    for (uint32_t i = 0; i < n / HLX_LANES; i++) {
        hlx_v x = src[i];
        hlx_v ax = Q6_Lh_abs_Lh_sat(x);
        /* y = |x| * 2 log2(e): Q12 * Q13 >> 14 = Q11 */
        hlx_v y = Q6_Lh_shr_LWwRh_rnd_sat(
            Q6_LWw_mpy_LhRh(ax, LOG2E2_Q13), 14);
        hlx_v t = hlx_exp2neg(y);
        hlx_v num = Q6_Lh_sub_LhLh(HLX_K(ONE_Q14), t);
        hlx_v den = Q6_Lh_add_LhLh(HLX_K(ONE_Q14), t);
        hlx_v q = hlx_div_q15(num, den);
        hlx_v neg = Q6_Lh_cmp_gt_LhLh(HLX_K(0), x);
        dst[i] = HLX_SELECT(neg, Q6_Lh_sub_LhLh(HLX_K(0), q), q);
    }
}

static int16_t ref_tanh(int16_t x)
{
    int16_t ax = x < 0 ? (x == -32768 ? 32767 : -x) : x;
    int16_t y = shr_rnd_sat((int32_t)ax * LOG2E2_Q13, 14);
    int16_t t = ref_exp2neg((uint16_t)y);
    int16_t q = ref_div_q15(ONE_Q14 - t, ONE_Q14 + t);
    return x < 0 ? -q : q;
}

int main(int argc, char **argv)
{
    long iters = bench_parse_n(argc, argv);
    bench_rng_t rng;
    bench_rng_seed(&rng, 0x2748u);

    hlx_init();
    int16_t *in = hlx_alloc(NELEM * sizeof(int16_t));
    int16_t *out = hlx_alloc(NELEM * sizeof(int16_t));
    if (!in || !out) {
        return bench_report("bench_tanh_hlx_i16", 0);
    }
    for (uint32_t i = 0; i < NELEM; i++) {
        in[i] = (int16_t)(bench_rng_next(&rng) % 32769) - 16384;
    }

    for (long it = 0; it < iters; it++) {
        hlx_tanh_i16(in, out, NELEM);
    }

    int ok = 1;
    for (uint32_t i = 0; i < NELEM && ok; i++) {
        ok = out[i] == ref_tanh(in[i]);
    }
    return bench_report("bench_tanh_hlx_i16", ok);
}
