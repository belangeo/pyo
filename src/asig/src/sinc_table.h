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

/** @file sinc_table.h
 * @brief Owned SincTable sample generation.
 */
#ifndef ASIG_SINC_TABLE_H
#define ASIG_SINC_TABLE_H

#include "data_table.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Generates sinc window function.
 *
 * Owns table storage and generation controls; keep initialized instances stationary.
 */
typedef struct
{
    asig_data_table storage; /**< Owned table and allocator; descriptor address is stable. */
    asig_sample freq; /**< Initially 2*pi radians. Finite sinc phase span in radians over either half of the table. */
    int windowed; /**< Nonzero applies a Hann window; zero leaves the sinc unwindowed. */
} asig_sinc_table;

/**
 * @brief Allocate a zero-filled table; configure controls and generate before reading.
 * @param self Uninitialized or destroyed storage; initialization sets the documented default controls.
 * @param size Sample count, at least two and no greater than INT_MAX / 2.
 * @param sampling_rate Finite positive sample rate in Hz.
 * @param allocator Copied allocator or NULL for default; allocator context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_sinc_table_init(
    asig_sinc_table *self,
    size_t size,
    double sampling_rate,
    const asig_allocator *allocator
);

/**
 * @brief Free samples after disconnecting borrowers and releasing exported buffers.
 * @param self Initialized, zero-initialized or destroyed storage; NULL is accepted.
 */
void asig_sinc_table_destroy(asig_sinc_table *self);

/**
 * @brief Generate samples and the interpolation guard using current controls.
 *
 * Resize via asig_data_table_resize on storage while no buffers are exported, then regenerate.
 * Calls must be serialized with all readers and writers. Generation takes no ownership of inputs.
 * @param self Initialized object; controls must contain finite values.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; invalid inputs preserve samples.
 */
asig_status asig_sinc_table_generate(asig_sinc_table *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_SINC_TABLE_H
