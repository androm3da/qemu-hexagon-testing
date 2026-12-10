/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 *
 * Where the HMX benchmarks keep their tiles.  Under linux-user any aligned
 * memory will do.  Standalone OS runs on the (simulated) hardware, where HMX
 * works on VTCM and the thread must enable the unit first.
 */

#ifndef QEMU_BENCH_HMX_PLATFORM_H
#define QEMU_BENCH_HMX_PLATFORM_H

#include <stdint.h>
#include <stdlib.h>

#if defined(__linux__)

static inline uint8_t *bench_hmx_alloc(size_t size)
{
    return aligned_alloc(0x10000, size);
}

#else

#include <hexagon_standalone.h>

#define BENCH_VTCM_VA   0xf0000000u
#define BENCH_VTCM_PAGE 0x10000u
#define BENCH_PAGE_64KB 4 /* add_translation_extended page size code */

/* Map 64KB of VTCM and enable HMX.  size must not exceed 64KB. */
static inline uint8_t *bench_hmx_alloc(size_t size)
{
    uint32_t pa;

    if (size > BENCH_VTCM_PAGE) {
        return NULL;
    }
    /* VTCM base: cfgtable word 0x38, in units of 64KB. */
    asm volatile("r1 = cfgbase\n"
                 "r1 = asl(r1, #5)\n"
                 "r2 = #0x38\n"
                 "r1 = memw_phys(r2, r1)\n"
                 "%0 = asl(r1, #16)\n"
                 : "=r"(pa) : : "r1", "r2");
    add_translation_extended(1, (void *)BENCH_VTCM_VA, pa, BENCH_PAGE_64KB,
                             7 /* XWR */, 6 /* cacheability */, 0, 0, 3);
    /* SSR.XE2: HMX enable. */
    asm volatile("r6 = ssr\n"
                 "r6 = setbit(r6, #26)\n"
                 "ssr = r6\n"
                 "isync\n"
                 : : : "r6");
    return (uint8_t *)BENCH_VTCM_VA;
}

#endif

#endif /* QEMU_BENCH_HMX_PLATFORM_H */
