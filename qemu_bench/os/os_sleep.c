/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 *
 * Timed sleeps (timer interrupts): several threads each sleep argv[1] times.
 * The guest asks for a fixed time, so a simulator whose guest clock follows the
 * host clock cannot finish faster than argv[1] * SLEEP_US.
 */

#include "bos.h"

#define THREADS 4
/* h2 misses a deadline that passes before the timeout is programmed. */
#define SLEEP_US 5000

static long sleeps;
static unsigned done[THREADS];

static void worker(void *arg)
{
    unsigned *count = arg;
    for (long i = 0; i < sleeps; i++) {
        bos_sleep_us(SLEEP_US);
        (*count)++;
    }
}

int main(int argc, char **argv)
{
    static bos_thread_t t[THREADS];
    sleeps = bos_parse_n(argc, argv);

    int n = 0;
    while (n < THREADS && !bos_thread_create(&t[n], worker, &done[n])) {
        n++;
    }
    int ok = n == THREADS;
    for (int i = 0; i < n; i++) {
        bos_thread_join(&t[i]);
        ok &= done[i] == sleeps;
    }
    return bench_report("os_sleep", ok);
}
