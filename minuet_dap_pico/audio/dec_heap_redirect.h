// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * Included first (-include) by the C decoder libraries: their malloc family
 * goes to the decoder heap (dec_heap.h).
 */
#pragma once

#include <stdlib.h>
#include <string.h>
#include "dec_heap.h"

#define malloc(n) dheap_malloc(n)
#define calloc(n, s) dheap_calloc(n, s)
#define realloc(p, n) dheap_realloc(p, n)
#define free(p) dheap_free(p)
