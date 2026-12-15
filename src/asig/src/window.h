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
 * @file window.h
 * @brief Sample-precision window generation without Python dependencies.
 */
#ifndef ASIG_WINDOW_H
#define ASIG_WINDOW_H

#include "types.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Window shapes with stable numeric values. */
typedef enum
{
    ASIG_WINDOW_RECTANGULAR = 0, /**< Rectangular window. */
    ASIG_WINDOW_HAMMING = 1, /**< Hamming window. */
    ASIG_WINDOW_HANN = 2, /**< Hann window. */
    ASIG_WINDOW_BARTLETT = 3, /**< Bartlett window. */
    ASIG_WINDOW_BLACKMAN = 4, /**< Blackman window. */
    ASIG_WINDOW_BLACKMAN_HARRIS_4 = 5, /**< Blackman harris 4 window. */
    ASIG_WINDOW_BLACKMAN_HARRIS_7 = 6, /**< Blackman harris 7 window. */
    ASIG_WINDOW_TUKEY = 7, /**< Tukey window. */
    ASIG_WINDOW_SINE = 8 /**< Sine window. */
} asig_window_type;

/**
 * @brief Generate a complete window without allocation; unrecognized types use Hann.
 * @param window Writable array of count samples.
 * @param count Positive sample count no greater than INT_MAX / 2. A singleton window is one.
 * @param wintype Window shape; uses sample-precision trigonometry.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the destination unchanged.
 */
asig_status asig_window_generate(asig_sample *window, size_t count, asig_window_type wintype);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_WINDOW_H
