/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 *
 * uint16 2x2 average pool on HLX.  HLX cannot move data between lanes, so the
 * image is stored as two planes, its even and its odd columns (a layout change
 * done once, before the timed loop); a window is then the same lane of four
 * vectors, which are added into 32 bits and shifted down with rounding.
 */

#include <stdint.h>
#include "bench_common.h"
#include "hlx_math.h"

#define ROWS 64u
#define COLS (2u * HLX_LANES)

HLX_KERNEL static void hlx_avgpool_u16(const uint16_t *even,
                                       const uint16_t *odd, uint16_t *out,
                                       uint32_t rows)
{
    const hlx_v *e = (const hlx_v *)even;
    const hlx_v *o = (const hlx_v *)odd;
    hlx_v *dst = (hlx_v *)out;

    for (uint32_t r = 0; r < rows / 2; r++) {
        hlx_vp sum = Q6_LWw_add_LuhLuh(e[2 * r], o[2 * r]);
        sum = Q6_LWw_add_LWwLuh(sum, e[2 * r + 1]);
        sum = Q6_LWw_add_LWwLuh(sum, o[2 * r + 1]);
        dst[r] = Q6_Luh_shr_LWuwRh_rnd_sat(sum, 2);
    }
}

int main(int argc, char **argv)
{
    long iters = bench_parse_n(argc, argv);
    bench_rng_t rng;
    bench_rng_seed(&rng, 0x2777u);

    hlx_init();
    uint16_t *even = hlx_alloc(ROWS * HLX_VEC_BYTES);
    uint16_t *odd = hlx_alloc(ROWS * HLX_VEC_BYTES);
    uint16_t *out = hlx_alloc(ROWS / 2 * HLX_VEC_BYTES);
    uint16_t *img = (uint16_t *)hlx_alloc(ROWS * COLS * sizeof(uint16_t));
    if (!even || !odd || !out || !img) {
        return bench_report("bench_avgpool_hlx_i16", 0);
    }
    for (uint32_t i = 0; i < ROWS * COLS; i++) {
        img[i] = (uint16_t)bench_rng_next(&rng);
    }
    for (uint32_t r = 0; r < ROWS; r++) {
        for (uint32_t c = 0; c < HLX_LANES; c++) {
            even[r * HLX_LANES + c] = img[r * COLS + 2 * c];
            odd[r * HLX_LANES + c] = img[r * COLS + 2 * c + 1];
        }
    }

    for (long it = 0; it < iters; it++) {
        hlx_avgpool_u16(even, odd, out, ROWS);
    }

    int ok = 1;
    for (uint32_t r = 0; r < ROWS / 2 && ok; r++) {
        for (uint32_t c = 0; c < HLX_LANES && ok; c++) {
            const uint16_t *a = img + 2 * r * COLS + 2 * c;
            uint32_t sum = (uint32_t)a[0] + a[1] + a[COLS] + a[COLS + 1];
            ok = out[r * HLX_LANES + c] == (uint16_t)((sum + 2) >> 2);
        }
    }
    return bench_report("bench_avgpool_hlx_i16", ok);
}
