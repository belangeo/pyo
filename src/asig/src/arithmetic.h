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

/**
 * @file arithmetic.h
 * @brief In-place output arithmetic kernels and mode selection.
 */

#ifndef ASIG_ARITHMETIC_H
#define ASIG_ARITHMETIC_H

#include "types.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Process an output block with a previously selected arithmetic mode.
 *
 * The mode chosen by asig_postprocess_select() determines whether each parameter uses scalar or audio. Audio
 * arrays must provide at least frames samples; unused fields are ignored. Kernels modify data in place
 * without allocating or validating buffer lengths.
 *
 * @param[in,out] data Writable array of frames samples.
 * @param[in] frames Nonnegative sample count.
 * @param[in] mul Scalar multiplier or audio multiplication/division source.
 * @param[in] add Scalar offset or audio addition/subtraction source.
 *
 * @see asig_postprocess_select
 */
typedef void (*asig_postprocess_fn)(asig_sample *data, int frames, asig_param mul, asig_param add);

/**
 * @brief Select an in-place arithmetic kernel for a pair of parameter modes.
 *
 * For either mode, 0 selects a scalar and 1 selects an audio buffer. Mode 2 selects an audio divisor for
 * mul_mode or an audio subtrahend for add_mode. The kernel multiplies or divides each input sample, then
 * adds or subtracts the offset. Scalar division and subtraction must already be represented as a reciprocal
 * multiplier and a negative offset.
 *
 * For audio division, values strictly between -0.00001 and 0.00001 are replaced with positive 0.00001.
 * Selection and kernel execution do not allocate memory.
 *
 * @param[in] mul_mode Multiplication mode: 0 scalar, 1 audio multiplication, or 2 audio division.
 * @param[in] add_mode Addition mode: 0 scalar, 1 audio addition, or 2 audio subtraction.
 *
 * @return The matching kernel, or NULL if either mode is outside [0, 2].
 *
 * @see asig_postprocess_fn
 */
asig_postprocess_fn asig_postprocess_select(int mul_mode, int add_mode);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_ARITHMETIC_H
