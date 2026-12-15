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

#ifndef ASIG_TABLE_INTERNAL_H
#define ASIG_TABLE_INTERNAL_H

#include "types.h"

#include <math.h>

/* Sample-precision generation math and phase constants. */
/* Half-cycle phase in radians. */
#define ASIG_PI 3.14159265358979323846
/* Full-cycle phase in radians. */
#define ASIG_TWOPI 6.28318530717958647692

#ifdef ASIG_USE_DOUBLE
/* Selected-precision sin operation. */
#define ASIG_SIN sin
/* Selected-precision cos operation. */
#define ASIG_COS cos
/* Selected-precision pow operation. */
#define ASIG_POW pow
/* Selected-precision log10 operation. */
#define ASIG_LOG10 log10
/* Selected-precision atan2 operation. */
#define ASIG_ATAN2 atan2
/* Selected-precision exp operation. */
#define ASIG_EXP exp
/* Selected-precision fabs operation. */
#define ASIG_FABS fabs
/* Selected-precision sqrt operation. */
#define ASIG_SQRT sqrt
/* Selected-precision floor operation. */
#define ASIG_FLOOR floor
/* Selected-precision fmod operation. */
#define ASIG_FMOD fmod
#else
/* Selected-precision sin operation. */
#define ASIG_SIN sinf
/* Selected-precision cos operation. */
#define ASIG_COS cosf
/* Selected-precision pow operation. */
#define ASIG_POW powf
/* Selected-precision log10 operation. */
#define ASIG_LOG10 log10f
/* Selected-precision atan2 operation. */
#define ASIG_ATAN2 atan2f
/* Selected-precision exp operation. */
#define ASIG_EXP expf
/* Selected-precision fabs operation. */
#define ASIG_FABS fabsf
/* Selected-precision sqrt operation. */
#define ASIG_SQRT sqrtf
/* Selected-precision floor operation. */
#define ASIG_FLOOR floorf
/* Selected-precision fmod operation. */
#define ASIG_FMOD fmodf
#endif // ASIG_USE_DOUBLE

#endif // ASIG_TABLE_INTERNAL_H
