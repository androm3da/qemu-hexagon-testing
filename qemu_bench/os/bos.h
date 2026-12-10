/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 *
 * The OS services the os_*.c benchmarks use, over QuRT, h2 or Linux, so that
 * every OS runs the same workload.  Build with -DBOS_QURT or -DBOS_H2; Linux
 * is detected from __linux__.
 */

#ifndef QEMU_BENCH_BOS_H
#define QEMU_BENCH_BOS_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bench_common.h"

#define BOS_MAX_THREADS 16
#define BOS_STACK_BYTES 16384

typedef void (*bos_fn)(void *);

#if defined(__linux__)

#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <sys/mman.h>
#include <time.h>

#define BOS_NAME "linux"

typedef struct {
    pthread_t id;
    bos_fn fn;
    void *arg;
} bos_thread_t;
typedef pthread_mutex_t bos_mutex_t;
typedef sem_t bos_sem_t;

static void *bos_trampoline(void *p)
{
    bos_thread_t *t = p;
    t->fn(t->arg);
    return NULL;
}

static inline int bos_thread_create(bos_thread_t *t, bos_fn fn, void *arg)
{
    t->fn = fn;
    t->arg = arg;
    return pthread_create(&t->id, NULL, bos_trampoline, t) ? -1 : 0;
}

static inline void bos_thread_join(bos_thread_t *t)
{
    pthread_join(t->id, NULL);
}

static inline void bos_mutex_init(bos_mutex_t *m) { pthread_mutex_init(m, NULL); }
static inline void bos_mutex_lock(bos_mutex_t *m) { pthread_mutex_lock(m); }
static inline void bos_mutex_unlock(bos_mutex_t *m) { pthread_mutex_unlock(m); }
static inline void bos_sem_init(bos_sem_t *s) { sem_init(s, 0, 0); }
static inline void bos_sem_post(bos_sem_t *s) { sem_post(s); }
static inline void bos_sem_wait(bos_sem_t *s) { sem_wait(s); }
static inline void bos_yield(void) { sched_yield(); }

static inline void bos_sleep_us(unsigned us)
{
    struct timespec ts = { us / 1000000, (us % 1000000) * 1000L };
    nanosleep(&ts, NULL);
}

/* Map fresh memory, so each use takes new TLB misses. */
#define BOS_MAP_BYTES 0x10000
static inline int bos_map_init(void) { return 0; }

static inline void *bos_map(unsigned slot, long *handle)
{
    (void)slot;
    (void)handle;
    void *p = mmap(NULL, BOS_MAP_BYTES, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return p == MAP_FAILED ? NULL : p;
}

static inline void bos_unmap(void *p, long handle)
{
    (void)handle;
    munmap(p, BOS_MAP_BYTES);
}

/* The kernel enables HVX on first use. */
static inline int bos_hvx_init(void) { return 0; }
static inline int bos_hvx_acquire(void) { return 0; }
static inline void bos_hvx_release(int unit) { (void)unit; }

#elif defined(BOS_QURT)

#include <qurt.h>

#define BOS_NAME "qurt"
#define BOS_PRIO 100

typedef struct {
    qurt_thread_t id;
    bos_fn fn;
    void *arg;
    void *stack;
} bos_thread_t;
typedef qurt_mutex_t bos_mutex_t;
typedef qurt_sem_t bos_sem_t;

static inline void bos_trampoline(void *p)
{
    bos_thread_t *t = p;
    t->fn(t->arg);
}

static inline int bos_thread_create(bos_thread_t *t, bos_fn fn, void *arg)
{
    qurt_thread_attr_t attr;
    t->fn = fn;
    t->arg = arg;
    t->stack = aligned_alloc(8, BOS_STACK_BYTES);
    qurt_thread_attr_init(&attr);
    qurt_thread_attr_set_name(&attr, "bos");
    qurt_thread_attr_set_stack_addr(&attr, t->stack);
    qurt_thread_attr_set_stack_size(&attr, BOS_STACK_BYTES);
    qurt_thread_attr_set_priority(&attr, BOS_PRIO);
    return qurt_thread_create(&t->id, &attr, bos_trampoline, t) == QURT_EOK
           ? 0 : -1;
}

static inline void bos_thread_join(bos_thread_t *t)
{
    int status;
    qurt_thread_join(t->id, &status);
    free(t->stack);
}

static inline void bos_mutex_init(bos_mutex_t *m) { qurt_mutex_init(m); }
static inline void bos_mutex_lock(bos_mutex_t *m) { qurt_mutex_lock(m); }
static inline void bos_mutex_unlock(bos_mutex_t *m) { qurt_mutex_unlock(m); }
static inline void bos_sem_init(bos_sem_t *s) { qurt_sem_init_val(s, 0); }
static inline void bos_sem_post(bos_sem_t *s) { qurt_sem_up(s); }
static inline void bos_sem_wait(bos_sem_t *s) { qurt_sem_down(s); }

/* QuRT has no yield: re-setting the priority requeues the thread. */
static inline void bos_yield(void)
{
    qurt_thread_t me = qurt_thread_get_id();
    qurt_thread_set_priority(me, qurt_thread_get_priority(me));
}

static inline void bos_sleep_us(unsigned us) { qurt_timer_sleep(us); }

/*
 * A QuRT process gets no argv; take the first number on the command line
 * ("runelf.pbn <program> <count> ...").
 */
static inline long bos_parse_n(int argc, char **argv)
{
    static char line[512];
    (void)argc;
    (void)argv;
    qurt_process_cmdline_get(line, sizeof(line) - 1);
    for (char *tok = strtok(line, " "); tok; tok = strtok(NULL, " ")) {
        char *end;
        long n = strtol(tok, &end, 10);
        if (!*end && n > 0) {
            return n;
        }
    }
    return 1;
}

#define BOS_MAP_BYTES 0x10000
static inline int bos_map_init(void) { return 0; }

static inline void *bos_map(unsigned slot, long *handle)
{
    qurt_mem_region_attr_t attr;
    qurt_mem_region_t region;
    unsigned va = 0;
    (void)slot;
    qurt_mem_region_attr_init(&attr);
    if (qurt_mem_region_create(&region, BOS_MAP_BYTES, qurt_mem_default_pool,
                               &attr) != QURT_EOK) {
        return NULL;
    }
    qurt_mem_region_attr_get(region, &attr);
    qurt_mem_region_attr_get_virtaddr(&attr, &va);
    *handle = (long)region;
    return (void *)va;
}

static inline void bos_unmap(void *p, long handle)
{
    (void)p;
    qurt_mem_region_delete((qurt_mem_region_t)handle);
}

static inline int bos_hvx_init(void) { return 0; }

static inline int bos_hvx_acquire(void)
{
    return qurt_hvx_lock(QURT_HVX_MODE_128B) == QURT_EOK ? 0 : -1;
}

static inline void bos_hvx_release(int unit)
{
    (void)unit;
    qurt_hvx_unlock();
}

#elif defined(BOS_H2)

#include <h2.h>
#include <h2_common_pmap.h>
#include <h2_vecaccess.h>

#define BOS_NAME "h2"
#define BOS_PRIO 10

/*
 * libh2 has no join.  A thread posts "done" and stops, and may still be on
 * its stack when the joiner wakes, so stacks are reused only after a full
 * trip around a pool much larger than the number of live threads.
 */
#define BOS_STACKS (4 * BOS_MAX_THREADS)
static unsigned long long bos_stacks[BOS_STACKS]
    [BOS_STACK_BYTES / sizeof(unsigned long long)];
static unsigned bos_next_stack; /* only the main thread creates threads */

typedef struct {
    bos_fn fn;
    void *arg;
    h2_sem_t done;
} bos_thread_t;
typedef h2_mutex_t bos_mutex_t;
typedef h2_sem_t bos_sem_t;

static inline void bos_trampoline(void *p)
{
    bos_thread_t *t = p;
    t->fn(t->arg);
    h2_sem_up(&t->done);
    h2_thread_stop(0);
}

static inline int bos_thread_create(bos_thread_t *t, bos_fn fn, void *arg)
{
    unsigned slot = bos_next_stack++ % BOS_STACKS;
    void *top = &bos_stacks[slot][BOS_STACK_BYTES / sizeof(unsigned long long)];
    t->fn = fn;
    t->arg = arg;
    h2_sem_init_val(&t->done, 0);
    int id = h2_thread_create((void *)bos_trampoline, top, t, BOS_PRIO);
    return (id == 0 || (id & 1)) ? -1 : 0;
}

static inline void bos_thread_join(bos_thread_t *t) { h2_sem_down(&t->done); }
static inline void bos_mutex_init(bos_mutex_t *m) { h2_mutex_init(m); }
static inline void bos_mutex_lock(bos_mutex_t *m) { h2_mutex_lock(m); }
static inline void bos_mutex_unlock(bos_mutex_t *m) { h2_mutex_unlock(m); }
static inline void bos_sem_init(bos_sem_t *s) { h2_sem_init_val(s, 0); }
static inline void bos_sem_post(bos_sem_t *s) { h2_sem_up(s); }
static inline void bos_sem_wait(bos_sem_t *s) { h2_sem_down(s); }
static inline void bos_yield(void) { h2_yield(); }
static inline void bos_sleep_us(unsigned us) { h2_nanosleep(us * 1000ull); }

/*
 * An h2 guest manages memory with pinned TLB entries; map pieces of VTCM,
 * which a guest has no mapping for until it asks.
 */
#define BOS_MAP_BYTES 0x10000
#define BOS_MAP_LOG2PAGES 4 /* 64KB */
static unsigned bos_vtcm_base;

static inline int bos_map_init(void)
{
    bos_vtcm_base = h2_info(INFO_VTCM_BASE);
    return bos_vtcm_base ? 0 : -1;
}

static inline void *bos_map(unsigned slot, long *handle)
{
    unsigned addr = bos_vtcm_base + (slot % 16) * BOS_MAP_BYTES;
    unsigned ppd = (((addr >> 12) & -(1u << BOS_MAP_LOG2PAGES)) << 1) |
                   (1u << BOS_MAP_LOG2PAGES);
    unsigned lo = ppd | (L1WB_L2C << 24) | (URWX << 28);
    unsigned hi = (addr >> 12) | (1u << 31);
    *handle = h2_tlb_alloc(((unsigned long long)hi << 32) | lo);
    return *handle < 0 ? NULL : (void *)addr;
}

static inline void bos_unmap(void *p, long handle)
{
    (void)p;
    h2_tlb_free(handle);
}

static h2_vecaccess_state_t bos_vacc;

static inline int bos_hvx_init(void)
{
    return h2_vecaccess_init(&bos_vacc, H2_VECACCESS_HVX_128);
}

static inline int bos_hvx_acquire(void)
{
    return h2_vecaccess_acquire(&bos_vacc).idx;
}

static inline void bos_hvx_release(int unit)
{
    h2_vecaccess_release(&bos_vacc, unit);
}

#else
#error "bos.h: build for Linux, or define BOS_QURT or BOS_H2"
#endif

#if !defined(BOS_QURT)
static inline long bos_parse_n(int argc, char **argv)
{
    return bench_parse_n(argc, argv);
}
#endif

#endif /* QEMU_BENCH_BOS_H */
