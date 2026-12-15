/*
 * SPDX-License-Identifier: ISC
 *
 * Copyright (c) 2026 Olivier Belanger
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

#ifndef ASIG_RECORD_INTERNAL_H
#define ASIG_RECORD_INTERNAL_H

#include "object.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Validate an integer sampling period without division by zero or zero-modulus rendering. */
static inline int record_period(double sample_rate, int rate)
{
    double period = rate > 0 ? sample_rate/rate : 0;

    return isfinite(period) && period >= 1 && period <= INT_MAX ? (int)period : 0;
}

/* Grow history outside rendering while preserving previous storage on allocation failure. */
static inline asig_status record_reserve(
    asig_object *base,
    void **storage,
    size_t *capacity,
    size_t needed,
    size_t item_size
)
{
    if (needed <= *capacity)
    {
        return ASIG_OK;
    }

    if (needed > SIZE_MAX/item_size)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    size_t grown = *capacity > SIZE_MAX/2 ? needed : *capacity*2;
    if (grown < needed || grown > SIZE_MAX/item_size)
    {
        grown = needed;
    }

    void *replacement = base->allocator.realloc(base->allocator.context,*storage,grown*item_size);
    if (!replacement)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    *storage = replacement;
    *capacity = grown;

    return ASIG_OK;
}

#endif // ASIG_RECORD_INTERNAL_H
