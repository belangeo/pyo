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

/** @file hrtf_data.h
 * @brief Owned mirrored HRTF measurements and prepared magnitude/phase spectra.
 */
#ifndef ASIG_HRTF_DATA_H
#define ASIG_HRTF_DATA_H

#include "allocator.h"
#include "fft_kernel.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Prepares head-related impulse responses for binaural spatialization.
 *
 * Rows cover -40 through 90 degrees in ten-degree increments. Measured azimuths cover a half-circle;
 * preparation mirrors and exchanges ears for the remaining half-circle and computes spectra.
 * Keep initialized storage stable and alive until all borrowing processors disconnect. Serialize access.
 *
 * Owned immutable prepared HRTF dataset on fourteen fixed elevation rows.
 */
typedef struct
{
    asig_allocator allocator; /**< Copied allocator; context remains host-owned. */
    int length; /**< Power-of-two impulse length in samples, at least eight. */
    asig_sample hrtf_diff[14]; /**< Azimuth step in degrees for each elevation row. */
    int files_per_folder[14]; /**< Measured directions in each half-circle row. */
    asig_sample **hrtf_left[14]; /**< Owned FFT workspace for left measurements. */
    asig_sample **hrtf_right[14]; /**< Owned FFT workspace for right measurements. */
    asig_sample **mag_left[14]; /**< Owned left magnitude spectra, length/2 bins per direction. */
    asig_sample **ang_left[14]; /**< Owned left phase spectra in radians. */
    asig_sample **mag_right[14]; /**< Owned right magnitude spectra. */
    asig_sample **ang_right[14]; /**< Owned right phase spectra in radians. */
    asig_sample **pointers; /**< Owned row-pointer storage. */
    asig_sample *storage; /**< Owned contiguous measurement/spectrum storage. */
} asig_hrtf_data;

/**
 * @brief Return the number of measured directions in one fixed elevation row.
 * @param row Elevation row index, zero through thirteen.
 * @return Measured half-circle direction count, or zero for an invalid row.
 */
int asig_hrtf_data_row_count(int row);

/**
 * @brief Check impulse length and dataset allocation limits.
 * @param length Impulse length in samples; must be a supported power of two at least eight.
 * @retval 1 Length and all allocation products are valid.
 * @retval 0 Length is invalid or an allocation product would overflow.
 */
int asig_hrtf_data_length_is_valid(int length);

/**
 * @brief Copy measured impulses, mirror ears and prepare magnitude/phase spectra without host callbacks.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param length Valid impulse length in samples, accepted by asig_hrtf_data_length_is_valid().
 * @param left Readable left impulses flattened by row, direction, then sample, with sum(row_count)*length samples.
 * @param right Readable right impulses in the same order and dimensions. Input arrays may be released on return.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; input arrays remain unchanged.
 */
asig_status asig_hrtf_data_init(
    asig_hrtf_data *self,
    int length,
    const asig_sample *left,
    const asig_sample *right,
    const asig_allocator *allocator
);

/**
 * @brief Free all prepared data; borrowing processors must disconnect first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_hrtf_data_destroy(asig_hrtf_data *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_HRTF_DATA_H
