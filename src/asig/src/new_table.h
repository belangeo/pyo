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

/** @file new_table.h
 * @brief Duration-based writable table storage.
 */
#ifndef ASIG_NEW_TABLE_H
#define ASIG_NEW_TABLE_H

#include "data_table.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Create an empty table ready for recording.
 *
 * See asig_table_rec to write samples in the table.
 *
 * Owns table storage and configuration; do not move or copy initialized objects.
 */
typedef struct
{
    asig_data_table storage; /**< Table descriptor and allocator. */
    asig_sample length; /**< Duration in seconds. */
} asig_new_table;

/**
 * @brief Allocate a zero-filled table, rounding length*rate to the nearest sample.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param length Finite positive duration in seconds; the rounded size must be positive.
 * @param sampling_rate Finite positive rate in Hz, stored and used at sample precision.
 * @param feedback Feedback gain, clamped to [-1,1].
 * @param allocator Copied allocator or NULL for default; context must outlive self. May point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_new_table_init(
    asig_new_table *self,
    asig_sample length,
    double sampling_rate,
    asig_sample feedback,
    const asig_allocator *allocator
);

/**
 * @brief Release owned storage after borrowers and buffer exports have disconnected.
 * @param self Initialized, zero-initialized or destroyed storage; NULL is accepted.
 */
void asig_new_table_destroy(asig_new_table *self);

/**
 * @brief Change duration, preserving the common prefix and zeroing newly added samples.
 * @param self Initialized owner, with no exported buffers and serialized readers/writers.
 * @param length Finite positive seconds, rounding to at least one sample.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure preserves samples and controls.
 */
asig_status asig_new_table_set_length(asig_new_table *self, asig_sample length);

/**
 * @brief Change the logical sample count and derive duration from it.
 * @param self Initialized owner with no exported buffers; serialize with all borrowers.
 * @param size Positive logical count accepted by asig_table_size_is_valid.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure preserves state.
 */
asig_status asig_new_table_set_size(asig_new_table *self, size_t size);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_NEW_TABLE_H
