/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 *
 * What the HLX benchmarks need from Standalone OS.  HLX (v85 and later) is a
 * vector unit with 2KB registers that works on VTCM, so the thread must map
 * VTCM, enable the unit in CCR and give it a vector stack (VSP) first.
 */

#ifndef QEMU_BENCH_HLX_PLATFORM_H
#define QEMU_BENCH_HLX_PLATFORM_H

#include <stdint.h>
#include <stddef.h>
#include <hexagon_standalone.h>
#include <hexagon_types.h>
#include <hlx_hexagon_protos.h>

#define HLX_VEC_BYTES 2048u
#define HLX_LANES     (HLX_VEC_BYTES / 2u) /* 16-bit lanes per vector */
#define HLX_VSP_BYTES (16u * HLX_VEC_BYTES)
#define HLX_VTCM_MAP  (1024u * 1024u)
#define BENCH_PAGE_1MB 6 /* add_translation_fixed page size code */

/* Never inlined and kept off the vector stack: HLX has a small register file
 * and no spill path, so every kernel is a small function of its own. */
#define HLX_KERNEL __attribute__((noinline, hlx_vector_stack_limit(0)))

static uint8_t *hlx_vtcm_next;
static uint8_t *hlx_vtcm_end;

/* Map the first 1MB of VTCM, enable HLX and point the vector stack at the
 * start of VTCM.  The rest is handed out by hlx_alloc(). */
static inline void hlx_init(void)
{
    uint32_t base;
    uint32_t tmp;

    /* VTCM base: cfgtable word 0x38, in units of 64KB. */
    asm volatile("r1 = cfgbase\n"
                 "r1 = asl(r1, #5)\n"
                 "r2 = #0x38\n"
                 "r1 = memw_phys(r2, r1)\n"
                 "%0 = asl(r1, #16)\n"
                 : "=r"(base) : : "r1", "r2");
    add_translation_fixed(1, (void *)(uintptr_t)base,
                          (void *)(uintptr_t)base, BENCH_PAGE_1MB, 0);
    /* CCR bit 28 enables HLX. */
    asm volatile("%0 = ccr\n"
                 "%0 = setbit(%0, #28)\n"
                 "ccr = %0\n"
                 "isync\n"
                 : "=&r"(tmp));
    asm volatile("c29 = %0\n"
                 : : "r"(base + HLX_VSP_BYTES));
    hlx_vtcm_next = (uint8_t *)(uintptr_t)base + HLX_VSP_BYTES;
    hlx_vtcm_end = (uint8_t *)(uintptr_t)base + HLX_VTCM_MAP;
}

/* A vector aligned block of VTCM, or NULL when there is no more. */
static inline void *hlx_alloc(size_t size)
{
    size = (size + HLX_VEC_BYTES - 1) & ~(size_t)(HLX_VEC_BYTES - 1);
    if ((size_t)(hlx_vtcm_end - hlx_vtcm_next) < size) {
        return NULL;
    }
    void *p = hlx_vtcm_next;
    hlx_vtcm_next += size;
    return p;
}

#endif /* QEMU_BENCH_HLX_PLATFORM_H */
