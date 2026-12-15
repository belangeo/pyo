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

/* Private numerical conversions and bounded wrapping shared by oscillator kernels. */
#ifndef ASIG_OSCILLATOR_INTERNAL_H
#define ASIG_OSCILLATOR_INTERNAL_H

#include "oscillator_table.h"
#include "interpolation.h"
#include "table.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Original cycle constants in double and sample precision. */
#define PI 3.1415926535897932384626433832795
/* Full cycle in radians. */
#define TWOPI (2 * PI)
/* Guarded shared sine samples. */
#define SINE_ARRAY asig_oscillator_sine_table
/* Guarded shared cosine samples. */
#define COSINE_ARRAY asig_oscillator_cosine_table
/* Exact reciprocal of the fixed table cycle length. */
#define ONE_OVER_512 ((asig_sample)(1.0 / 512.0))

/* Selected-precision mathematical operations match scalar argument conversion. */
#ifdef ASIG_USE_DOUBLE
#define MYCOS cos
#define MYEXP exp
#define MYFABS fabs
#define MYFMOD fmod
#define MYPOW pow
#define MYSIN sin
#else
#define MYCOS cosf
#define MYEXP expf
#define MYFABS fabsf
#define MYFMOD fmodf
#define MYPOW powf
#define MYSIN sinf
#endif // ASIG_USE_DOUBLE

/* Saturate before integer conversion while retaining all defined truncations. */
static inline int oscillator_int(double value)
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

/* Bound signed table offsets without converting nonfinite or out-of-range values. */
static inline ptrdiff_t oscillator_offset(double value)
{
    if (isnan(value))
    {
        return 0;
    }

    if ((long double)value >= PTRDIFF_MAX)
    {
        return PTRDIFF_MAX;
    }

    if ((long double)value <= PTRDIFF_MIN)
    {
        return PTRDIFF_MIN;
    }

    return (ptrdiff_t)value;
}

/* Preserve feedback/depth clipping, including propagation of NaN. */
static inline asig_sample _clip(asig_sample value)
{
    if (value < 0)
    {
        return 0;
    }

    if (value >= 1)
    {
        return 1;
    }

    return value;
}

/* Preserve integer wrapping for ordinary phases, using a remainder beyond signed limits. */
static inline double Osc_clip(double value, ptrdiff_t size)
{
    if (!isfinite(value) || size <= 0)
    {
        return 0;
    }

    if (value < 0)
    {
        double quotient = -value / size;
        if ((long double)quotient < PTRDIFF_MAX &&
            (long double)((ptrdiff_t)quotient + 1) * size <= PTRDIFF_MAX)
        {
            value += ((ptrdiff_t)quotient + 1) * size;
        }
        else
        {
            value = fmod(value, size);
            if (value < 0)
            {
                value += size;
            }
        }
    }
    else if (value >= size)
    {
        double quotient = value / size;
        if ((long double)quotient < PTRDIFF_MAX &&
            (long double)(ptrdiff_t)quotient * size <= PTRDIFF_MAX)
        {
            value -= (ptrdiff_t)quotient * size;
        }
        else
        {
            value = fmod(value, size);
        }
    }

    if (value < 0 || (long double)value >= size)
    {
        return 0;
    }

    return value;
}

/* Preserve sample-precision signed integer wrapping of the fixed 512-sample cycle. */
static inline asig_sample Sine_clip(asig_sample value)
{
    if (!isfinite(value))
    {
        return 0;
    }

    if (value < 0)
    {
        asig_sample quotient = -value * ONE_OVER_512;
        if ((double)quotient < INT_MAX && (int)quotient + 1 <= INT_MAX / 512)
        {
            value += ((int)quotient + 1) * 512;
        }
        else
        {
            value = fmod(value, 512);
            if (value < 0)
            {
                value += 512;
            }
        }
    }
    else if (value >= 512)
    {
        asig_sample quotient = value * ONE_OVER_512;
        if ((double)quotient <= INT_MAX && (int)quotient <= INT_MAX / 512)
        {
            value -= (int)quotient * 512;
        }
        else
        {
            value = fmod(value, 512);
        }
    }

    if (value < 0 || value >= 512)
    {
        return 0;
    }

    return value;
}

/* Reject unavailable table descriptors before a kernel touches their sample storage. */
static inline int oscillator_table_valid(const asig_table *table)
{
    return table && table->data && asig_table_size_is_valid(table->size);
}

#endif // ASIG_OSCILLATOR_INTERNAL_H
