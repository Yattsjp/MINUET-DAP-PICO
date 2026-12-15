// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
/*
 * Free heap. The Pico SDK stops the program when malloc fails, so large or
 * unbounded allocations check this first.
 */
#pragma once

#include <cstddef>
#include <malloc.h>

#include "dec_heap.h"

#if defined(__arm__)
extern "C" char __StackLimit;
extern "C" void *_sbrk(ptrdiff_t incr);
static inline size_t heap_free()
{
    struct mallinfo mi = mallinfo();
    char *top = (char *)_sbrk(0);
    return (size_t)(&__StackLimit - top) + mi.fordblks;
}
#else
static inline size_t heap_free()
{
    return (size_t)1 << 30;
}
#endif

// room for the buffers of a decoder: the free part of the decoder heap, or
// else the general heap beyond what is kept for the rest of the player
static inline size_t decoder_heap_room()
{
    size_t d = dheap_largest();
    size_t g = heap_free();
    g = (g > 16 * 1024) ? g - 16 * 1024 : 0;
    return (d > g) ? d : g;
}
