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

/** @file pad_synth_table.h
 * @brief PadSynth harmonic spectrum table.
 */
#ifndef ASIG_PAD_SYNTH_TABLE_H
#define ASIG_PAD_SYNTH_TABLE_H

#include "data_table.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Generates wavetable with the PadSynth algorithm from Nasca Octavian Paul.
 *
 * This object generates a wavetable with the PadSynth algorithm describe here:
 *
 * http://zynaddsubfx.sourceforge.net/doc/PADsynth/PADsynth.htm
 *
 * This algorithm generates some large wavetables that can be played at different speeds to get the
 * desired sound. This algorithm describes only how these wavetables are generated. The result is a
 * perfectly looped wavetable.
 *
 * To get the desired pitch from the table, the playback speed must be `sr / table size`. This speed can
 * be transposed to obtain different pitches from a single wavetable.
 *
 * Owns table storage and configuration; do not move or copy initialized objects.
 */
typedef struct
{
    asig_data_table storage; /**< Table descriptor and allocator. */
    asig_sample basefreq; /**< Fundamental frequency in Hz. */
    asig_sample spread; /**< Harmonic frequency exponent. */
    asig_sample bw; /**< Bandwidth in cents. */
    asig_sample bwscl; /**< Harmonic bandwidth exponent. */
    int nharms; /**< Harmonic count. */
    asig_sample damp; /**< Harmonic attenuation factor. */
    asig_sample *workspace; /**< Owned FFT scratch allocation. */
    asig_sample *amp; /**< Amplitude spectrum inside workspace. */
    asig_sample *inframe; /**< Packed inverse FFT input inside workspace. */
    asig_sample *twiddle[4]; /**< Prepared trigonometric rows inside workspace. */
} asig_pad_synth_table;

/**
 * @brief Allocate a default 440 Hz PadSynth table and FFT workspace without generating samples.
 * @param self Uninitialized or destroyed object; failed initialization is safe to destroy.
 * @param size Power-of-two transform size accepted by asig_fft_size_is_valid.
 * @param sampling_rate Finite positive rate in Hz.
 * @param allocator Copied allocator or NULL for default; context must outlive self. May point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_pad_synth_table_init(
    asig_pad_synth_table *self,
    size_t size,
    double sampling_rate,
    const asig_allocator *allocator
);

/**
 * @brief Release table and FFT workspace after all borrowers have disconnected.
 * @param self Initialized, zero-initialized or destroyed storage; NULL is accepted.
 */
void asig_pad_synth_table_destroy(asig_pad_synth_table *self);

/**
 * @brief Replace table/workspace allocations, preserving generation controls and the common sample prefix.
 * @param self Initialized owner with no buffer exports; serialize against borrowers.
 * @param size Supported power-of-two transform size.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure preserves state.
 */
asig_status asig_pad_synth_table_set_size(asig_pad_synth_table *self, size_t size);

/**
 * @brief Generate the harmonic spectrum, random phases, inverse FFT, normalization and wrap guard.
 * Uses the C library rand sequence; hosts may seed it before generation and must serialize access.
 * @param self Initialized object with finite controls, basefreq>0, bw>0 and nharms>=1.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid controls leave samples unchanged.
 */
asig_status asig_pad_synth_table_generate(asig_pad_synth_table *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_PAD_SYNTH_TABLE_H
