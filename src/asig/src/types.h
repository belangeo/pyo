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
 * @file types.h
 * @brief Sample precision, result codes, and arithmetic parameter values.
 */

#ifndef ASIG_TYPES_H
#define ASIG_TYPES_H

#include <stddef.h>
#include <stdint.h>

#ifdef ASIG_USE_DOUBLE

/**
 * @brief Double-precision audio sample.
 *
 * Define ASIG_USE_DOUBLE consistently in every translation unit to use double samples; otherwise samples are
 * float. Use the same setting as the linked library.
 */
typedef double asig_sample;
#else

/**
 * @brief Single-precision audio sample.
 *
 * Define ASIG_USE_DOUBLE consistently in every translation unit to use double samples; otherwise samples are
 * float. Use the same setting as the linked library.
 */
typedef float asig_sample;
#endif // ASIG_USE_DOUBLE

/** @brief Results returned by initialization and configuration functions. */
typedef enum
{
    ASIG_OK = 0, /**< The operation succeeded. */
    ASIG_INVALID_ARGUMENT = 1, /**< An argument or requested state is invalid. */
    ASIG_OUT_OF_MEMORY = 2, /**< An allocation or reallocation failed. */
    ASIG_IO_ERROR = 3, /**< An external resource could not be opened or accessed. */
    ASIG_UNSUPPORTED_FORMAT = 4, /**< The selected backend does not support this format. */
    ASIG_MALFORMED_FILE = 5 /**< File structure or audio data is truncated or inconsistent. */
} asig_status;

/**
 * @brief Scalar or audio-rate argument supplied to an arithmetic kernel.
 *
 * The selected kernel mode determines which member is used. This value does not own or retain audio storage.
 */
typedef struct
{
    asig_sample scalar; /**< Value used in scalar mode. */
    const asig_sample *audio; /**< Borrowed sample array used in audio mode. */
} asig_param;

#endif // ASIG_TYPES_H
