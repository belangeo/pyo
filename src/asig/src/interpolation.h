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

/** @file interpolation.h
 * @brief Guarded table interpolation in sample precision.
 */
#ifndef ASIG_INTERPOLATION_H
#define ASIG_INTERPOLATION_H

#include "types.h"

#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Table interpolation modes; zero selects linear interpolation. */
typedef enum
{
    ASIG_INTERPOLATION_DEFAULT = 0,
    ASIG_INTERPOLATION_NONE = 1,
    ASIG_INTERPOLATION_LINEAR = 2,
    ASIG_INTERPOLATION_COSINE = 3,
    ASIG_INTERPOLATION_CUBIC = 4
} asig_interpolation;

/**
 * @brief Interpolate a borrowed guarded table without allocating or modifying it.
 * @param data Borrowed array of size logical samples followed by one guard sample.
 * @param index Integer position, from zero through size inclusive.
 * @param fraction Fractional position in [0,1); use zero at index == size.
 * @param size Positive logical length in samples.
 * @return Interpolated sample, or zero for NULL data, zero size, or index > size.
 * The endpoint returns the guard; cubic size-one always returns data[0].
 */
typedef asig_sample (*asig_interpolation_fn)(
    const asig_sample *data,
    size_t index,
    asig_sample fraction,
    size_t size
);

/**
 * @brief Read the integer sample from an initialized guarded table.
 * @param data Borrowed size+1 sample array; NULL returns zero.
 * @param index Integer position in [0,size]; larger indices return zero.
 * @param fraction Fractional position in [0,1), zero at the endpoint.
 * @param size Positive logical sample count; zero returns zero.
 * @return Sample value; the endpoint returns the guard, except cubic size-one returns data[0].
 */
asig_sample asig_interpolate_nointerp(
    const asig_sample *data,
    size_t index,
    asig_sample fraction,
    size_t size
);

/**
 * @brief Interpolate linearly from an initialized guarded table.
 * @param data Borrowed size+1 sample array; NULL returns zero.
 * @param index Integer position in [0,size]; larger indices return zero.
 * @param fraction Fractional position in [0,1), zero at the endpoint.
 * @param size Positive logical sample count; zero returns zero.
 * @return Sample value; the endpoint returns the guard, except cubic size-one returns data[0].
 */
asig_sample asig_interpolate_linear(
    const asig_sample *data,
    size_t index,
    asig_sample fraction,
    size_t size
);

/**
 * @brief Interpolate with a cosine curve from an initialized guarded table.
 * @param data Borrowed size+1 sample array; NULL returns zero.
 * @param index Integer position in [0,size]; larger indices return zero.
 * @param fraction Fractional position in [0,1), zero at the endpoint.
 * @param size Positive logical sample count; zero returns zero.
 * @return Sample value; the endpoint returns the guard, except cubic size-one returns data[0].
 */
asig_sample asig_interpolate_cosine(
    const asig_sample *data,
    size_t index,
    asig_sample fraction,
    size_t size
);

/**
 * @brief Interpolate with cubic edge extrapolation from an initialized guarded table.
 * @param data Borrowed size+1 sample array; NULL returns zero.
 * @param index Integer position in [0,size]; larger indices return zero.
 * @param fraction Fractional position in [0,1), zero at the endpoint.
 * @param size Positive logical sample count; zero returns zero.
 * @return Sample value; the endpoint returns the guard, except cubic size-one returns data[0].
 */
asig_sample asig_interpolate_cubic(
    const asig_sample *data,
    size_t index,
    asig_sample fraction,
    size_t size
);

/**
 * @brief Select a cached interpolation callback.
 * @param mode Mode 0 through 4; zero selects linear.
 * @return Callback with the guarded-table contract, or NULL for an unsupported mode.
 */
asig_interpolation_fn asig_interpolation_select(int mode);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_INTERPOLATION_H
