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

#ifndef ASIG_PV_INTERNAL_H
#define ASIG_PV_INTERNAL_H

#include "random.h"
#include "table.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Sample-precision functions match the public sample build. */
#ifdef ASIG_USE_DOUBLE
#define PV_SIN sin
#define PV_POW pow
#define PV_LOG log
#define PV_FLOOR floor
#define PV_FMOD fmod
#else
#define PV_SIN sinf
#define PV_POW powf
#define PV_LOG logf
#define PV_FLOOR floorf
#define PV_FMOD fmodf
#endif // ASIG_USE_DOUBLE

/* Original angular constant, retaining evaluation at double precision. */
#define PV_TWO_PI 6.283185307179586476925286766559

static inline int pv_table_valid(const asig_table *table)
{
    return table && table->data && table->size > 0 && table->size <= INT_MAX;
}

static inline int pv_bin_index(double value, int limit)
{
    if (!isfinite(value) || value < 0 || value >= limit)
    {
        return -1;
    }

    return (int)value;
}

static inline int pv_delay_index(double value, int frames)
{
    if (isnan(value) || value <= 0)
    {
        return 0;
    }

    if (value >= frames)
    {
        return frames-1;
    }

    return (int)value;
}

static inline int pv_shift_index(double value, int bins)
{
    if (isnan(value))
    {
        return 0;
    }

    if (value < -bins)
    {
        return -bins;
    }

    if (value > bins)
    {
        return bins;
    }

    return (int)value;
}

static inline asig_sample pv_wrap(asig_sample value, asig_sample period)
{
    if (!isfinite(value))
    {
        return 0;
    }

    if (value > period*64 || value < -period*64)
    {
        value = PV_FMOD(value,period);
    }
    while (value >= period)
    {
        value -= period;
    }
    while (value < 0)
    {
        value += period;
    }

    if (value >= period)
    {
        value = 0;
    }

    return value;
}

#endif // ASIG_PV_INTERNAL_H
