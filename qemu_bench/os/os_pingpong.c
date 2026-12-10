/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 *
 * Blocking handoff between two threads (wakeup and context switch): argv[1]
 * round trips through a pair of semaphores.
 */

#include "bos.h"

static bos_sem_t ping, pong;
static long rounds;
static volatile long token;

static void responder(void *arg)
{
    (void)arg;
    for (long i = 0; i < rounds; i++) {
        bos_sem_wait(&ping);
        token++;
        bos_sem_post(&pong);
    }
}

int main(int argc, char **argv)
{
    static bos_thread_t t;
    rounds = bos_parse_n(argc, argv);
    bos_sem_init(&ping);
    bos_sem_init(&pong);

    int ok = !bos_thread_create(&t, responder, NULL);
    if (ok) {
        for (long i = 0; i < rounds; i++) {
            bos_sem_post(&ping);
            bos_sem_wait(&pong);
            ok &= token == i + 1;
        }
        bos_thread_join(&t);
    }
    return bench_report("os_pingpong", ok);
}
