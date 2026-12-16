/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 *
 * int16 softmax on HLX, over the ROWS rows of every column at once (each lane
 * is its own softmax), input in Q10, output in Q15.  exp(x - max) is
 * 2^-((max - x) log2(e)) as in the tanh benchmark; the sum of the ROWS terms is
 * the divisor, and each term is divided by it with the same shift-and-subtract.
 */

#include <stdint.h>
#include "bench_common.h"
#include "hlx_math.h"

#define ROWS 8u
#define LOG2E_Q14 23637 /* log2(e) in Q14 */

HLX_KERNEL static void hlx_softmax_i16(const int16_t *in, int16_t *out,
                                       uint32_t cols)
{
    for (uint32_t c = 0; c < cols / HLX_LANES; c++) {
        const hlx_v *src = (const hlx_v *)in + c;
        hlx_v *dst = (hlx_v *)out + c;
        hlx_v mx = src[0];
        hlx_v sum = HLX_K(0);

        for (uint32_t r = 1; r < ROWS; r++) {
            mx = Q6_Lh_max_LhLh(mx, src[r * cols / HLX_LANES]);
        }
        for (uint32_t r = 0; r < ROWS; r++) {
            hlx_v d = Q6_Lh_sub_LhLh(mx, src[r * cols / HLX_LANES]);
            /* (max - x) * log2(e): Q10 * Q14 >> 13 = Q11 */
            hlx_v y = Q6_Lh_shr_LWwRh_rnd_sat(
                Q6_LWw_mpy_LhRh(d, LOG2E_Q14), 13);
            /* Q14 >> 3 = Q11, so the sum of ROWS terms still fits */
            hlx_v e = Q6_Lh_shr_LhRh(hlx_exp2neg(y), 3);
            /* the terms wait in the output, there is no room for them in
             * the registers */
            dst[r * cols / HLX_LANES] = e;
            sum = Q6_Lh_add_LhLh(sum, e);
        }
        for (uint32_t r = 0; r < ROWS; r++) {
            dst[r * cols / HLX_LANES] =
                hlx_div_q15(dst[r * cols / HLX_LANES], sum);
        }
    }
}

static void ref_softmax(const int16_t *in, int16_t *out, uint32_t cols)
{
    for (uint32_t c = 0; c < cols; c++) {
        int16_t mx = in[c];
        int16_t e[ROWS];
        uint16_t sum = 0;

        for (uint32_t r = 1; r < ROWS; r++) {
            mx = in[r * cols + c] > mx ? in[r * cols + c] : mx;
        }
        for (uint32_t r = 0; r < ROWS; r++) {
            int16_t d = (int16_t)(mx - in[r * cols + c]);
            int16_t y = shr_rnd_sat((int32_t)d * LOG2E_Q14, 13);
            e[r] = ref_exp2neg((uint16_t)y) >> 3;
            sum += e[r];
        }
        for (uint32_t r = 0; r < ROWS; r++) {
            out[r * cols + c] = ref_div_q15(e[r], sum);
        }
    }
}

int main(int argc, char **argv)
{
    long iters = bench_parse_n(argc, argv);
    bench_rng_t rng;
    bench_rng_seed(&rng, 0x2506u);

    const uint32_t cols = 2 * HLX_LANES;
    hlx_init();
    int16_t *in = hlx_alloc(ROWS * cols * sizeof(int16_t));
    int16_t *out = hlx_alloc(ROWS * cols * sizeof(int16_t));
    int16_t *ref = hlx_alloc(ROWS * cols * sizeof(int16_t));
    if (!in || !out || !ref) {
        return bench_report("bench_softmax_hlx_i16", 0);
    }
    for (uint32_t i = 0; i < ROWS * cols; i++) {
        in[i] = (int16_t)(bench_rng_next(&rng) % 8001) - 4000;
    }

    ref_softmax(in, ref, cols);
    for (long it = 0; it < iters; it++) {
        hlx_softmax_i16(in, out, cols);
    }

    int ok = 1;
    for (uint32_t i = 0; i < ROWS * cols && ok; i++) {
        ok = out[i] == ref[i];
    }
    return bench_report("bench_softmax_hlx_i16", ok);
}
