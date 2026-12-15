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

/** @file cheby_table.h
 * @brief Owned ChebyTable sample generation.
 */
#ifndef ASIG_CHEBY_TABLE_H
#define ASIG_CHEBY_TABLE_H

#include "data_table.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Chebyshev polynomials of the first kind.
 *
 * Uses Chebyshev coefficients to generate stored polynomial functions which, under waveshaping, can be
 * used to split a sinusoid into harmonic partials having a pre-definable spectrum.
 *
 * Owns table storage and generation controls; keep initialized instances stationary.
 */
typedef struct
{
    asig_data_table storage; /**< Owned table and allocator; descriptor address is stable. */
} asig_cheby_table;

/**
 * @brief Allocate a zero-filled table; configure controls and generate before reading.
 * @param self Uninitialized or destroyed storage; initialization clears all controls.
 * @param size Sample count, at least two and no greater than INT_MAX / 2.
 * @param sampling_rate Finite positive sample rate in Hz.
 * @param allocator Copied allocator or NULL for default; allocator context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_cheby_table_init(
    asig_cheby_table *self,
    size_t size,
    double sampling_rate,
    const asig_allocator *allocator
);

/**
 * @brief Free samples after disconnecting borrowers and releasing exported buffers.
 * @param self Initialized, zero-initialized or destroyed storage; NULL is accepted.
 */
void asig_cheby_table_destroy(asig_cheby_table *self);

/**
 * @brief Generate samples and the interpolation guard using current controls.
 *
 * Resize via asig_data_table_resize on storage while no buffers are exported, then regenerate.
 * Calls must be serialized with all readers and writers. Generation takes no ownership of inputs.
 * @param self Initialized object; controls must contain finite values.
 * @param amplitudes Array of count harmonic amplitudes, borrowed for this call; NULL only if count is zero.
 * @param count Number of amplitudes; Chebyshev uses at most twelve.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; invalid inputs preserve samples.
 */
asig_status asig_cheby_table_generate(asig_cheby_table *self, const asig_sample *amplitudes, size_t count);

/**
 * @brief Generate the smoothed Chebyshev normalization curve, optionally normalizing positive table peaks.
 * @param self Initialized owner; sym==0 also scales logical table samples when their positive peak exceeds one.
 * @param sym Zero for the positive-half curve, nonzero for symmetric reciprocal-peak normalization.
 * @param samps Writable array of count samples, disjoint from owned samples.
 * @param count Exactly storage.table.size/2 samples.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid arguments preserve the table and output.
 * Serialize against readers/writers. Does not allocate and retains the existing table guard.
 */
asig_status asig_cheby_table_normalization(asig_cheby_table *self, int sym, asig_sample *samps, size_t count);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_CHEBY_TABLE_H
