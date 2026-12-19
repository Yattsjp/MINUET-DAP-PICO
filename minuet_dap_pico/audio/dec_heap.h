// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * Heap of its own for the large, short lived buffers: the decoders and the
 * artwork decoders. The general heap keeps the small, long lived objects
 * (strings, folder lists, tags); were both mixed, every track change would
 * leave small objects in the holes of the freed decoder buffers until a
 * decoder no longer finds a contiguous block (seen after about 50 album
 * changes). The buffers of this heap are freed again and again, so it does
 * not fragment for good: it is empty whenever no decoder runs.
 *
 * When it is full, the general heap is used (if it has room); when neither
 * has room, NULL is returned, so the decoder stops with an error instead
 * of the whole player.
 */
#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

void *dheap_malloc(size_t size);
void *dheap_calloc(size_t n, size_t size);
void *dheap_realloc(void *p, size_t size);
void dheap_free(void *p);

size_t dheap_size(void);      // bytes of the heap
size_t dheap_used(void);      // bytes in use now (headers included)
size_t dheap_peak(void);      // most bytes in use since start
size_t dheap_largest(void);   // largest free block
unsigned dheap_fallbacks(void); // allocations that went to the general heap
unsigned dheap_failures(void);  // allocations that failed

#ifdef __cplusplus
}

#include <new>
// a C++ object in this heap (NULL when there is no room)
template <class T> T *dheap_new()
{
    void *p = dheap_malloc(sizeof(T));
    return p ? new (p) T() : nullptr;
}
template <class T> void dheap_delete(T *p)
{
    if (p)
    {
        p->~T();
        dheap_free(p);
    }
}
#endif
