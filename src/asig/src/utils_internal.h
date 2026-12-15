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

#ifndef ASIG_UTILS_INTERNAL_H
#define ASIG_UTILS_INTERNAL_H

#include "types.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Full-cycle phase for the polyphase window. */
#define UTILS_TWOPI 6.28318530717958647692

/* Selected-precision numerical operations. */
#ifdef ASIG_USE_DOUBLE
/* Selected-precision numerical operation. */
#define UTILS_POW pow
/* Selected-precision numerical operation. */
#define UTILS_LOG10 log10
/* Selected-precision numerical operation. */
#define UTILS_LOG2 log2
/* Selected-precision numerical operation. */
#define UTILS_FABS fabs
/* Selected-precision numerical operation. */
#define UTILS_COS cos
/* Selected-precision numerical operation. */
#define UTILS_SIN sin
#else
/* Selected-precision numerical operation. */
#define UTILS_POW powf
/* Selected-precision numerical operation. */
#define UTILS_LOG10 log10f
/* Selected-precision numerical operation. */
#define UTILS_LOG2 log2f
/* Selected-precision numerical operation. */
#define UTILS_FABS fabsf
/* Selected-precision numerical operation. */
#define UTILS_COS cosf
/* Selected-precision numerical operation. */
#define UTILS_SIN sinf
#endif // ASIG_USE_DOUBLE

/* Bound previously undefined float-to-integer pitch conversions. */
static inline int utils_integer(double value)
{
    if (isnan(value))
    {
        return 0;
    }

    return value >= INT_MAX ? INT_MAX : value <= INT_MIN ? INT_MIN : (int)value;
}

#endif // ASIG_UTILS_INTERNAL_H
