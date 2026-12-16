/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 *
 * int16 3x3 convolution on HLX, interior pixels only.  HLX cannot move data
 * between lanes, so the image is kept as three planes, each shifted one more
 * column left (done once, before the timed loop): the nine taps of a pixel are
 * then the same lane of nine vectors, which are multiply-accumulated with the
 * mask's scalars and shifted down with rounding.
 */

#include <stdint.h>
#include "bench_common.h"
#include "hlx_math.h"

#define ROWS 66u
#define SHIFT 6

static const int16_t mask[3][3] = {{3, 8, 3}, {8, 22, 8}, {3, 8, 3}};

HLX_KERNEL static void hlx_conv3x3_i16(const int16_t *plane0,
                                       const int16_t *plane1,
                                       const int16_t *plane2, int16_t *out,
                                       uint32_t rows)
{
    const hlx_v *p[3] = {(const hlx_v *)plane0, (const hlx_v *)plane1,
                         (const hlx_v *)plane2};
    hlx_v *dst = (hlx_v *)out;

    for (uint32_t r = 0; r + 2 < rows; r++) {
        hlx_vp acc = Q6_LWw_mpy_LhRh(p[0][r], mask[0][0]);
        acc = Q6_LWw_mpyacc_LhRh(acc, p[1][r], mask[0][1]);
        acc = Q6_LWw_mpyacc_LhRh(acc, p[2][r], mask[0][2]);
        acc = Q6_LWw_mpyacc_LhRh(acc, p[0][r + 1], mask[1][0]);
        acc = Q6_LWw_mpyacc_LhRh(acc, p[1][r + 1], mask[1][1]);
        acc = Q6_LWw_mpyacc_LhRh(acc, p[2][r + 1], mask[1][2]);
        acc = Q6_LWw_mpyacc_LhRh(acc, p[0][r + 2], mask[2][0]);
        acc = Q6_LWw_mpyacc_LhRh(acc, p[1][r + 2], mask[2][1]);
        acc = Q6_LWw_mpyacc_LhRh(acc, p[2][r + 2], mask[2][2]);
        dst[r] = Q6_Lh_shr_LWwRh_rnd_sat(acc, SHIFT);
    }
}

int main(int argc, char **argv)
{
    long iters = bench_parse_n(argc, argv);
    bench_rng_t rng;
    bench_rng_seed(&rng, 0x2c0cu);

    hlx_init();
    const uint32_t width = HLX_LANES + 2;
    int16_t *img = hlx_alloc(ROWS * width * sizeof(int16_t));
    int16_t *plane[3];
    for (int s = 0; s < 3; s++) {
        plane[s] = hlx_alloc(ROWS * HLX_VEC_BYTES);
    }
    int16_t *out = hlx_alloc((ROWS - 2) * HLX_VEC_BYTES);
    if (!img || !plane[0] || !plane[1] || !plane[2] || !out) {
        return bench_report("bench_conv_hlx_i16", 0);
    }
    for (uint32_t i = 0; i < ROWS * width; i++) {
        img[i] = (int16_t)(bench_rng_next(&rng) % 4001) - 2000;
    }
    for (uint32_t r = 0; r < ROWS; r++) {
        for (int s = 0; s < 3; s++) {
            for (uint32_t c = 0; c < HLX_LANES; c++) {
                plane[s][r * HLX_LANES + c] = img[r * width + c + s];
            }
        }
    }

    for (long it = 0; it < iters; it++) {
        hlx_conv3x3_i16(plane[0], plane[1], plane[2], out, ROWS);
    }

    int ok = 1;
    for (uint32_t r = 0; r + 2 < ROWS && ok; r++) {
        for (uint32_t c = 0; c < HLX_LANES && ok; c++) {
            int32_t acc = 0;
            for (int ky = 0; ky < 3; ky++) {
                for (int kx = 0; kx < 3; kx++) {
                    acc += mask[ky][kx] * img[(r + ky) * width + c + kx];
                }
            }
            ok = out[r * HLX_LANES + c] == shr_rnd_sat(acc, SHIFT);
        }
    }
    return bench_report("bench_conv_hlx_i16", ok);
}
