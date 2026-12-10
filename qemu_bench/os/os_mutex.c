/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 *
 * Lock contention: more threads than hardware threads each take one mutex
 * argv[1] times, sometimes yielding while holding it.
 */

#include "bos.h"

#define THREADS 8

static bos_mutex_t lock;
static long iters;
static volatile long counter;

static void worker(void *arg)
{
    (void)arg;
    for (long i = 0; i < iters; i++) {
        bos_mutex_lock(&lock);
        counter++;
        if ((i & 15) == 0) {
            bos_yield();
        }
        bos_mutex_unlock(&lock);
    }
}

int main(int argc, char **argv)
{
    static bos_thread_t t[THREADS];
    iters = bos_parse_n(argc, argv);
    bos_mutex_init(&lock);

    int n = 0;
    while (n < THREADS && !bos_thread_create(&t[n], worker, NULL)) {
        n++;
    }
    for (int i = 0; i < n; i++) {
        bos_thread_join(&t[i]);
    }
    return bench_report("os_mutex", n == THREADS && counter == THREADS * iters);
}
