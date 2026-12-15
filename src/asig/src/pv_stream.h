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

/** @file pv_stream.h
 * @brief Native phase-vocoder processing and frame storage.
 */
#ifndef ASIG_PV_STREAM_H
#define ASIG_PV_STREAM_H

#include "server.h"
#include "fft_kernel.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Shares rotating magnitude and frequency frames between phase vocoder processors.
 *
 * Borrowed rotating spectral frames; hosts serialize edits and keep storage alive while connected.
 */
typedef struct
{
    double sr; /**< Effective sample rate in Hz. */
    int bufsize; /**< Fixed samples per audio block. */
    int size; /**< FFT length, a supported power of two at least eight. */
    int overlaps; /**< Positive power of two no greater than size. */
    asig_sample **magn; /**< Borrowed overlaps rows of size/2 magnitudes. */
    asig_sample **freq; /**< Borrowed overlaps rows of size/2 instantaneous frequencies in Hz. */
    int *count; /**< Borrowed bufsize counters in [size-size/overlaps, size-1]. */
    int valid; /**< Nonzero for usable frames; zero after preparation/processing failure. */
} asig_pv_stream;

/**
 * @brief Check PV dimensions and allocation products without allocating.
 * @param frames Positive samples per block.
 * @param size FFT length, power of two at least eight.
 * @param overlaps Positive power of two no greater than size.
 * @retval 1 Dimensions and allocation products are supported.
 * @retval 0 A dimension or allocation product is invalid.
 */
int asig_pv_stream_size_is_valid(int frames, int size, int overlaps);

/**
 * @brief Validate live borrowed frame storage, metadata and counter bounds without mutation.
 * @param self Descriptor to check; NULL is accepted as invalid.
 * @param sample_rate Required effective sample rate in Hz.
 * @param frames Required positive block length in samples.
 * @retval 1 The descriptor is valid and compatible, including every row and counter.
 * @retval 0 Storage, current block, dimensions or configuration are invalid.
 */
int asig_pv_stream_is_valid(const asig_pv_stream *self, double sample_rate, int frames);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_PV_STREAM_H
