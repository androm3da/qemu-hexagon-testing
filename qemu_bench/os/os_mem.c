/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 *
 * Address space churn (TLB): argv[1] times, map 64KB, touch every 4KB page of
 * it, check the contents and unmap.
 */

#include "bos.h"

int main(int argc, char **argv)
{
    long rounds = bos_parse_n(argc, argv);
    int ok = !bos_map_init();

    for (long r = 0; r < rounds && ok; r++) {
        long handle = 0;
        volatile uint32_t *p = bos_map(r, &handle);
        if (!p) {
            ok = 0;
            break;
        }
        for (unsigned off = 0; off < BOS_MAP_BYTES / 4; off += 0x1000 / 4) {
            p[off] = r + off;
        }
        for (unsigned off = 0; off < BOS_MAP_BYTES / 4; off += 0x1000 / 4) {
            ok &= p[off] == (uint32_t)(r + off);
        }
        bos_unmap((void *)p, handle);
    }
    return bench_report("os_mem", ok);
}
