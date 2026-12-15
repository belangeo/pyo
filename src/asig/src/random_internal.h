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

#ifndef ASIG_RANDOM_INTERNAL_H
#define ASIG_RANDOM_INTERNAL_H

#include "random.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Math functions follow the selected sample precision. */
#ifdef ASIG_USE_DOUBLE
#define RANDOM_LOG log
#define RANDOM_LOG10 log10
#define RANDOM_POW pow
#define RANDOM_TAN tan
#else
#define RANDOM_LOG logf
#define RANDOM_LOG10 log10f
#define RANDOM_POW powf
#define RANDOM_TAN tanf
#endif // ASIG_USE_DOUBLE

/* Bound float-to-integer conversions without changing ordinary truncation. */
static inline int random_integer(double value)
{
    if (isnan(value))
    {
        return 0;
    }

    if (value >= INT_MAX)
    {
        return INT_MAX;
    }

    if (value <= INT_MIN)
    {
        return INT_MIN;
    }

    return (int)value;
}

/* Clamp the rounded uniform endpoint to the last valid pool entry. */
static inline int random_choice_index(asig_sample value, int count)
{
    int index = random_integer(value*count);

    return index < 0 ? 0 : index >= count ? count-1 : index;
}

/* Keep walker step moduli representable and nonzero. */
static inline unsigned int random_walker_modulo(double value)
{
    if (!isfinite(value) || value < 2)
    {
        return 2;
    }

    if (value >= UINT_MAX)
    {
        return UINT_MAX;
    }

    return (unsigned int)value;
}

#endif // ASIG_RANDOM_INTERNAL_H
