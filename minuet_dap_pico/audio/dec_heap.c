// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
/*
 * Decoder heap (see dec_heap.h): first fit over one static area, blocks with
 * an 8 byte header, free neighbours joined while searching. Both cores use
 * it (core0: decoders, core1: artwork), so it is guarded by a spin lock.
 */
#include "dec_heap.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef DHEAP_SIZE
#ifdef MINUET_DHEAP_SIZE
#define DHEAP_SIZE MINUET_DHEAP_SIZE // boards/: more on the RP2350
#else
#define DHEAP_SIZE (64 * 1024)
#endif
#endif

// room kept in the general heap when the decoder heap is full
#define DHEAP_GENERAL_RESERVE (12 * 1024)

#if defined(__arm__)
#include "hardware/sync.h"
#include <malloc.h>
extern char __StackLimit;
extern void *_sbrk(ptrdiff_t incr);
static size_t general_free(void)
{
    struct mallinfo mi = mallinfo();
    char *top = (char *)_sbrk(0);
    return (size_t)(&__StackLimit - top) + mi.fordblks;
}
// a fixed lock: both cores may get here first, so it is not claimed at run
// time (the player runs no OS that would use it)
#define lock_hw spin_lock_instance(PICO_SPINLOCK_ID_OS1)
static uint32_t lock(void)
{
    return spin_lock_blocking(lock_hw);
}
static void unlock(uint32_t s)
{
    spin_unlock(lock_hw, s);
}
#else
static size_t general_free(void)
{
    return (size_t)1 << 30;
}
static uint32_t lock(void)
{
    return 0;
}
static void unlock(uint32_t s)
{
    (void)s;
}
#endif

typedef struct
{
    uint32_t size; // bytes of the block, header included, multiple of 8
    uint32_t used;
} block_t;

#define HDR ((uint32_t)sizeof(block_t))
#define MIN_SPLIT 32u

static uint64_t area_store[DHEAP_SIZE / 8];
static uint8_t *const area = (uint8_t *)area_store;
static int ready = 0;
static size_t used_bytes = 0, peak_bytes = 0;
static unsigned fallbacks = 0, failures = 0;

static inline block_t *at(uint32_t off)
{
    return (block_t *)(area + off);
}

static inline int in_area(const void *p)
{
    return (const uint8_t *)p >= area && (const uint8_t *)p < area + DHEAP_SIZE;
}

static void init(void)
{
    if (!ready)
    {
        at(0)->size = DHEAP_SIZE;
        at(0)->used = 0;
        ready = 1;
    }
}

// join the free blocks that follow the free block at `off`
static void join(uint32_t off)
{
    block_t *b = at(off);
    for (;;)
    {
        uint32_t nx = off + b->size;
        if (nx >= DHEAP_SIZE || at(nx)->used)
        {
            return;
        }
        b->size += at(nx)->size;
    }
}

static void split(uint32_t off, uint32_t need)
{
    block_t *b = at(off);
    if (b->size >= need + MIN_SPLIT)
    {
        block_t *r = at(off + need);
        r->size = b->size - need;
        r->used = 0;
        b->size = need;
    }
}

static void *alloc_locked(uint32_t need)
{
    init();
    for (uint32_t off = 0; off < DHEAP_SIZE; off += at(off)->size)
    {
        block_t *b = at(off);
        if (b->used)
        {
            continue;
        }
        join(off);
        if (b->size >= need)
        {
            split(off, need);
            b->used = 1;
            used_bytes += b->size;
            if (used_bytes > peak_bytes)
            {
                peak_bytes = used_bytes;
            }
            return area + off + HDR;
        }
    }
    return NULL;
}

static uint32_t block_need(size_t size)
{
    if (size > DHEAP_SIZE)
    {
        return 0;
    }
    uint32_t need = ((uint32_t)size + 7u) & ~7u;
    need += HDR;
    return (need < 16u) ? 16u : need;
}

// the general heap, only while it keeps some room for the rest of the player
static void *general_malloc(size_t size)
{
    if (size + DHEAP_GENERAL_RESERVE > general_free())
    {
        return NULL;
    }
    return malloc(size);
}

void *dheap_malloc(size_t size)
{
    if (size == 0)
    {
        size = 1;
    }
    void *p = NULL;
    uint32_t need = block_need(size);
    if (need)
    {
        uint32_t s = lock();
        p = alloc_locked(need);
        unlock(s);
    }
    if (!p)
    {
        p = general_malloc(size);
        uint32_t s = lock();
        if (p)
        {
            fallbacks++;
        }
        else
        {
            failures++;
        }
        unlock(s);
    }
    return p;
}

void *dheap_calloc(size_t n, size_t size)
{
    if (size && n > (size_t)-1 / size)
    {
        return NULL;
    }
    void *p = dheap_malloc(n * size);
    if (p)
    {
        memset(p, 0, n * size);
    }
    return p;
}

void dheap_free(void *p)
{
    if (!p)
    {
        return;
    }
    if (!in_area(p))
    {
        free(p);
        return;
    }
    uint32_t s = lock();
    block_t *b = (block_t *)((uint8_t *)p - HDR);
    if (b->used)
    {
        b->used = 0;
        used_bytes -= b->size;
        join((uint32_t)((uint8_t *)b - area));
    }
    unlock(s);
}

void *dheap_realloc(void *p, size_t size)
{
    if (!p)
    {
        return dheap_malloc(size);
    }
    if (size == 0)
    {
        dheap_free(p);
        return NULL;
    }
    if (!in_area(p))
    {
        // a block of the general heap stays there
        return realloc(p, size);
    }
    uint32_t need = block_need(size);
    uint32_t s = lock();
    block_t *b = (block_t *)((uint8_t *)p - HDR);
    uint32_t off = (uint32_t)((uint8_t *)b - area);
    uint32_t old = b->size;
    if (need)
    {
        // grow (or shrink) in place: the free blocks after it are joined
        b->used = 0;
        join(off);
        b->used = 1;
        if (b->size >= need)
        {
            split(off, need);
            used_bytes = used_bytes - old + b->size;
            if (used_bytes > peak_bytes)
            {
                peak_bytes = used_bytes;
            }
            unlock(s);
            return p;
        }
        // keep the old size (the joined blocks stay free)
        split(off, old);
        used_bytes = used_bytes - old + b->size;
        old = b->size;
    }
    unlock(s);
    void *q = dheap_malloc(size);
    if (q)
    {
        memcpy(q, p, old - HDR);
        dheap_free(p);
    }
    return q;
}

size_t dheap_size(void)
{
    return DHEAP_SIZE;
}

size_t dheap_used(void)
{
    return used_bytes;
}

size_t dheap_peak(void)
{
    return peak_bytes;
}

size_t dheap_largest(void)
{
    uint32_t s = lock();
    init();
    uint32_t best = 0;
    for (uint32_t off = 0; off < DHEAP_SIZE; off += at(off)->size)
    {
        if (!at(off)->used)
        {
            join(off);
            if (at(off)->size > best)
            {
                best = at(off)->size;
            }
        }
    }
    unlock(s);
    return best > HDR ? best - HDR : 0;
}

unsigned dheap_fallbacks(void)
{
    return fallbacks;
}

unsigned dheap_failures(void)
{
    return failures;
}
