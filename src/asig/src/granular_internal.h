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

/* Private checked table access shared by granular processors. */
#ifndef ASIG_GRANULAR_INTERNAL_H
#define ASIG_GRANULAR_INTERNAL_H

#include "table.h"

#include <limits.h>
#include <math.h>

/* Validate guarded descriptors before retaining a native connection. */
static inline int granular_table_valid(const asig_table *table)
{
    return table && table->data && asig_table_size_is_valid(table->size) &&
        table->size <= INT_MAX / 4 && isfinite(table->sampling_rate) && table->sampling_rate > 0;
}

/* Convert sample coordinates without nonfinite or overflowing integer casts. */
static inline ptrdiff_t granular_index(double position)
{
    return isfinite(position) && position >= 0 && position < (double)PTRDIFF_MAX / 2 ? (ptrdiff_t)position : 0;
}

/* Read a guarded sample; stale grain positions after resource shrink return silence. */
static inline asig_sample granular_sample(const asig_sample *data, size_t size, ptrdiff_t index)
{
    return data && index >= 0 && (size_t)index <= size ? data[index] : 0;
}

/* Bound loop arithmetic before converting seconds/positions to signed offsets. */
static inline long granular_offset(double value)
{
    if (!isfinite(value))
    {
        return 0;
    }

    if (value > LONG_MAX / 8)
    {
        return LONG_MAX / 8;
    }

    if (value < -LONG_MAX / 8)
    {
        return -LONG_MAX / 8;
    }

    return (long)value;
}

#endif // ASIG_GRANULAR_INTERNAL_H
