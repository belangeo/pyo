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

/** @file osc_value.h
 * @brief Borrowed typed OSC message descriptors.
 */
#ifndef ASIG_OSC_VALUE_H
#define ASIG_OSC_VALUE_H

#include "types.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Supported OSC tags, including payload-free boolean and nil values. */
typedef enum
{
    ASIG_OSC_INT32 = 'i',
    ASIG_OSC_INT64 = 'h',
    ASIG_OSC_FLOAT = 'f',
    ASIG_OSC_DOUBLE = 'd',
    ASIG_OSC_STRING = 's',
    ASIG_OSC_BLOB = 'b',
    ASIG_OSC_MIDI = 'm',
    ASIG_OSC_CHAR = 'c',
    ASIG_OSC_TRUE = 'T',
    ASIG_OSC_FALSE = 'F',
    ASIG_OSC_NIL = 'N'
} asig_osc_type;

/**
 * @brief Represents a binary data argument in an OSC message.
 *
 * Borrowed byte span; data is readable for size bytes and may be NULL only for an empty span.
 */
typedef struct
{
    const void *data; /**< Borrowed bytes. */
    size_t size; /**< Byte count, not element count. */
} asig_osc_blob;

/**
 * @brief Represents one typed argument in an OSC message.
 *
 * Typed borrowed OSC value; the type selects the active union member.
 */
typedef struct
{
    asig_osc_type type; /**< Wire tag. Boolean/nil tags use no union member. */
    union
    {
        int32_t int32_value; /**< Signed 32-bit integer. */
        int64_t int64_value; /**< Signed 64-bit integer. */
        float float_value; /**< IEEE single-precision number. */
        double double_value; /**< IEEE double-precision number. */
        const char *string_value; /**< Borrowed NUL-terminated string; encoding follows the sender. */
        asig_osc_blob blob; /**< Borrowed byte span. */
        uint8_t midi[4]; /**< Port, status, data1 and data2 bytes. */
        uint32_t character; /**< ASCII character code, zero through 127 for sending. */
    } value; /**< Payload selected by type. */
} asig_osc_value;

/**
 * @brief Consume a borrowed typed message on the polling thread; copy any retained data before returning.
 * @param object Borrowed callback owner, kept alive by the host through polling.
 * @param path Borrowed NUL-terminated message path, valid only during this call.
 * @param values Borrowed count-element array; strings/blobs are valid only during this call.
 * @param count Number of values, including boolean/nil tags; zero permits values to be NULL.
 */
typedef void (*asig_osc_callback)(void *object, const char *path, const asig_osc_value *values, size_t count);
#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_OSC_VALUE_H
