/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 *
 * HVX context sharing: more threads than HVX contexts, each repeatedly
 * acquiring a context, doing vector arithmetic and yielding while it holds it.
 * argv[1] rounds per thread.
 */

#include <hexagon_types.h>
#include <hvx_hexagon_protos.h>

#include "bos.h"

#define THREADS 8
#define STEPS 64
#define LANES 32

static long rounds;
static unsigned bad[THREADS];

/*
 * Not inlined: the compiler must not move any vector instruction to before the
 * context is acquired.
 */
static __attribute__((noinline)) void compute(unsigned me, uint32_t *out)
{
    HVX_Vector x = Q6_V_vzero();
    for (unsigned k = 0; k < STEPS; k++) {
        x = Q6_Vw_vadd_VwVw(x, Q6_V_vsplat_R(me + k));
        if (k == STEPS / 2) {
            bos_yield();
        }
    }
    *(HVX_Vector *)out = x;
}

static void worker(void *arg)
{
    unsigned me = (uintptr_t)arg;
    static uint32_t out[THREADS][LANES] __attribute__((aligned(128)));

    for (long r = 0; r < rounds; r++) {
        int unit = bos_hvx_acquire();
        if (unit < 0) {
            bad[me]++;
            return;
        }
        compute(me, out[me]);
        bos_hvx_release(unit);
        for (unsigned l = 0; l < LANES; l++) {
            bad[me] += out[me][l] != STEPS * me + STEPS * (STEPS - 1) / 2;
        }
    }
}

int main(int argc, char **argv)
{
    static bos_thread_t t[THREADS];
    rounds = bos_parse_n(argc, argv);
    int ok = !bos_hvx_init();

    int n = 0;
    while (ok && n < THREADS &&
           !bos_thread_create(&t[n], worker, (void *)(uintptr_t)n)) {
        n++;
    }
    ok &= n == THREADS;
    for (int i = 0; i < n; i++) {
        bos_thread_join(&t[i]);
        ok &= bad[i] == 0;
    }
    return bench_report("os_hvx", ok);
}
