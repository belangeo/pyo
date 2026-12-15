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

/** @file spectrum.h
 * @brief Native spectrum processing.
 */
#ifndef ASIG_SPECTRUM_H
#define ASIG_SPECTRUM_H

#include "object.h"
#include "fft_kernel.h"
#include "window.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Spectrum analyzer and display.
 *
 * Spectrum measures the magnitude of an input signal versus frequency within a user defined range. It
 * can show both magnitude and frequency on linear or logarithmic scale.
 *
 * Borrowed sources must outlive connections. Initialize before use; disconnect consumers before destruction.
 *
 * Owned spectrum state. Keep at a stable address; serialize processing and edits.
 */
typedef struct
{
    asig_object base; /**< Scheduling and silent output buffer. */
    const asig_stream *input; /**< Borrowed input. */
    int size; /**< Transform length in samples. */
    int hsize; /**< Half transform length. */
    int incount; /**< Next sample offset. */
    asig_window_type window_type; /**< Window selector. */
    asig_sample *storage; /**< Owned workspace. */
    asig_sample *input_buffer; /**< Overlapped input history. */
    asig_sample *inframe; /**< FFT input. */
    asig_sample *outframe; /**< Packed FFT output. */
    asig_sample *window; /**< Window coefficients. */
    asig_sample *magnitude; /**< Smoothed magnitudes, hsize samples. */
    asig_sample *last_magnitude; /**< Temporal smoothing history. */
    asig_sample *tmpmag; /**< Frequency smoothing workspace with guards. */
    asig_sample *twiddle[4]; /**< Transform coefficients within storage. */
} asig_spectrum;

/**
 * @brief Initialize inactive analysis without registration.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive rate in Hz.
 * @param frames Positive block length in samples.
 * @param input Borrowed readable source of at least frames samples; owner outlives connection.
 * @param size Power of two, at least 2 samples.
 * @param window_type Window selector; unknown IDs use Hann.
 * @param allocator Callbacks to copy, or NULL for standard allocation.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_spectrum_init(
    asig_spectrum *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int size,
    asig_window_type window_type,
    const asig_allocator *allocator
);

/**
 * @brief Replace transform storage and reset analysis history atomically.
 * @param self Initialized analyzer.
 * @param size Power of two, at least 2 samples.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure preserves state.
 */
asig_status asig_spectrum_set_size(asig_spectrum *self, int size);

/**
 * @brief Change the window without resetting history.
 * @param self Initialized analyzer.
 * @param window_type Window ID; unknown IDs select Hann.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT.
 */
asig_status asig_spectrum_set_window(asig_spectrum *self, asig_window_type window_type);

/**
 * @brief Replace the borrowed source without resetting history.
 * @param self Initialized analyzer.
 * @param input Readable source of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves connection.
 */
asig_status asig_spectrum_set_input(asig_spectrum *self, const asig_stream *input);

/**
 * @brief Compute overlapped and smoothed magnitudes without allocation.
 * @param self Initialized analyzer with a live source.
 */
void asig_spectrum_process(asig_spectrum *self);

/**
 * @brief Interpolate the current smoothed magnitude.
 * @param self Initialized analyzer.
 * @param position Fractional bin index, clamped at endpoints; nonfinite positions return zero.
 * @return Linear interpolated magnitude, in normalized FFT amplitude units.
 */
asig_sample asig_spectrum_get_magnitude(const asig_spectrum *self, asig_sample position);

/**
 * @brief Unregister and free all owned storage.
 * @param self Initialized, zeroed, or destroyed storage; NULL is accepted.
 */
void asig_spectrum_destroy(asig_spectrum *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_SPECTRUM_H
