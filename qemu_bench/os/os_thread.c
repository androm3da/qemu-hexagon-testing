/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 *
 * Thread creation and exit: argv[1] rounds, each creating and joining a
 * group of threads.
 */

#include "bos.h"

#define GROUP 4

static void worker(void *arg)
{
    unsigned *v = arg;
    *v = *v * 3 + 1;
}

int main(int argc, char **argv)
{
    long rounds = bos_parse_n(argc, argv);
    static bos_thread_t t[GROUP];
    static unsigned val[GROUP];
    unsigned long long sum = 0, expect = 0;
    int ok = 1;

    for (long r = 0; r < rounds && ok; r++) {
        int n = 0;
        for (; n < GROUP; n++) {
            val[n] = r + n;
            expect += (unsigned)(r + n) * 3 + 1;
            if (bos_thread_create(&t[n], worker, &val[n])) {
                printf("os_thread: create refused, round %ld thread %d\n", r, n);
                ok = 0;
                break;
            }
        }
        while (n-- > 0) {
            bos_thread_join(&t[n]);
            sum += val[n];
        }
    }
    return bench_report("os_thread", ok && sum == expect);
}
