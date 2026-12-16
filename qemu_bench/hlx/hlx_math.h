/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 *
 * Fixed-point building blocks the HLX benchmarks share, each as an HLX
 * routine and as the scalar routine that must give the same bits.  HLX has
 * 16-bit lanes and no floating point, so exp and division are built from
 * multiplies, shifts and compares.
 */

#ifndef QEMU_BENCH_HLX_MATH_H
#define QEMU_BENCH_HLX_MATH_H

#include <stdint.h>
#include "bench_hlx_platform.h"

typedef HLX_Vector hlx_v;
typedef HLX_VectorPair hlx_vp;

/* 2^-f for f in [0, 1) as a Q15 fraction, in Q14: a degree 4 polynomial. */
#define EXP2_C0 16384
#define EXP2_C1 (-11357)
#define EXP2_C2 3936
#define EXP2_C3 (-909)
#define EXP2_C4 158
#define ONE_Q14 16384

/* --- scalar twins ---------------------------------------------------------- */

static inline int16_t sat16(int32_t v)
{
    return v > 32767 ? 32767 : v < -32768 ? -32768 : (int16_t)v;
}

/* shr(w, s):rnd:sat, s > 0 */
static inline int16_t shr_rnd_sat(int32_t w, int s)
{
    return sat16((int32_t)(((int64_t)w + (1LL << (s - 1))) >> s));
}

/* 2^-f in Q14 for f in Q15, then >> n. */
static inline int16_t ref_exp2neg(uint16_t y_q11)
{
    int16_t n = y_q11 >> 11;
    int16_t f = (int16_t)((y_q11 & 2047) << 4);
    int16_t p = EXP2_C4;

    p = EXP2_C3 + shr_rnd_sat((int32_t)p * f, 15);
    p = EXP2_C2 + shr_rnd_sat((int32_t)p * f, 15);
    p = EXP2_C1 + shr_rnd_sat((int32_t)p * f, 15);
    p = EXP2_C0 + shr_rnd_sat((int32_t)p * f, 15);
    return p >> n;
}

/* num / den as a Q15 fraction, num <= den < 32768, by long division. */
static inline int16_t ref_div_q15(uint16_t num, uint16_t den)
{
    uint16_t rem = num;
    uint16_t q = 0;

    for (int i = 0; i < 15; i++) {
        uint32_t r2 = (uint32_t)rem << 1;
        if (r2 >= den) {
            rem = (uint16_t)(r2 - den);
            q = (q << 1) | 1;
        } else {
            rem = (uint16_t)r2;
            q = q << 1;
        }
    }
    return (int16_t)q;
}

/* --- HLX ------------------------------------------------------------------- */

#define HLX_K(x) Q6_Lh_equals_Rh(x)

/* mask < 0 ? a : b per lane.  The instruction is x = (v < 0) ? u : x. */
#define HLX_SELECT(mask, a, b) Q6_Lh_mux_LhLhLh(b, a, mask)

/* One vector of 2^-y (y in Q11, unsigned) in Q14. */
static inline hlx_v hlx_exp2neg(hlx_v y)
{
    hlx_v n = Q6_Luh_shr_LuhRh(y, 11);
    hlx_v f = Q6_L_and_LL(y, HLX_K(2047));
    /* f << 4 as f + f, four times: HLX has no left shift by a register */
    f = Q6_Lh_add_LhLh(f, f);
    f = Q6_Lh_add_LhLh(f, f);
    f = Q6_Lh_add_LhLh(f, f);
    f = Q6_Lh_add_LhLh(f, f);
    hlx_v p = HLX_K(EXP2_C4);

    p = Q6_Lh_add_LhLh(HLX_K(EXP2_C3),
                       Q6_Lh_shr_LWwRh_rnd_sat(Q6_LWw_mpy_LhLh(p, f), 15));
    p = Q6_Lh_add_LhLh(HLX_K(EXP2_C2),
                       Q6_Lh_shr_LWwRh_rnd_sat(Q6_LWw_mpy_LhLh(p, f), 15));
    p = Q6_Lh_add_LhLh(HLX_K(EXP2_C1),
                       Q6_Lh_shr_LWwRh_rnd_sat(Q6_LWw_mpy_LhLh(p, f), 15));
    p = Q6_Lh_add_LhLh(HLX_K(EXP2_C0),
                       Q6_Lh_shr_LWwRh_rnd_sat(Q6_LWw_mpy_LhLh(p, f), 15));
    return Q6_Lh_shr_LhLh(p, n);
}

/* num / den as a Q15 fraction in each lane. */
static inline hlx_v hlx_div_q15(hlx_v num, hlx_v den)
{
    hlx_v rem = num;
    hlx_v q = HLX_K(0);
    hlx_v denm1 = Q6_Lh_sub_LhLh(den, HLX_K(1));

    for (int i = 0; i < 15; i++) {
        hlx_v r2 = Q6_Lh_add_LhLh(rem, rem);
        /* r2 > den - 1, unsigned: the mask is -1 where the lane can subtract */
        hlx_v mask = Q6_Lh_cmp_gt_LuhLuh(r2, denm1);
        rem = HLX_SELECT(mask, Q6_Lh_sub_LhLh(r2, den), r2);
        q = Q6_Lh_sub_LhLh(Q6_Lh_add_LhLh(q, q), mask);
    }
    return q;
}

#endif /* QEMU_BENCH_HLX_MATH_H */
