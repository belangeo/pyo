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

#ifndef ASIG_CACHE_LAYOUT_INTERNAL_H
#define ASIG_CACHE_LAYOUT_INTERNAL_H

#include "types.h"

/* Small states retain their compact physical layout. */
#define ASIG_CACHE_MIN_PLANE_SAMPLES 512

/* Congruent large planes are separated by at least one typical cache line. */
#define ASIG_CACHE_PADDING_SAMPLES 16

/* Half-page strides can concentrate hot arrays in very few L1 cache sets. */
#define ASIG_CACHE_ALIAS_BYTES 2048

/* Select a physical stride without changing the logical plane length. */
static inline size_t cache_plane_stride(size_t length)
{
    if (length >= ASIG_CACHE_MIN_PLANE_SAMPLES &&
        length % (ASIG_CACHE_ALIAS_BYTES / sizeof(asig_sample)) == 0 &&
        length <= SIZE_MAX - ASIG_CACHE_PADDING_SAMPLES)
    {
        return length + ASIG_CACHE_PADDING_SAMPLES;
    }

    return length;
}

#endif // ASIG_CACHE_LAYOUT_INTERNAL_H
