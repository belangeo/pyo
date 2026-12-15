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

/** @file centroid.h
 * @brief Native centroid analysis with owned stream and borrowed audio input.
 */
#ifndef ASIG_CENTROID_H
#define ASIG_CENTROID_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Computes the spectral centroid of an input signal.
 *
 * Output signal is the spectral centroid, in Hz, of the input signal. It indicates where the "center of
 * mass" of the spectrum is. Perceptually, it has a robust connection with the impression of "brightness"
 * of a sound.
 *
 * Centroid does its computation with two overlaps, so a new output value comes every half of the FFT
 * window size.
 *
 * Input and arithmetic sources are borrowed and must outlive their connections. Hosts serialize
 * processing, setters and destruction. Use the common base API for arithmetic and scheduling.
 *
 * Owned centroid processor; do not copy or move initialized instances.
 */
typedef struct
{
    asig_object base; /**< Owned stream, output, arithmetic and configuration. */
    const asig_stream *input; /**< Borrowed readable block of at least base.bufsize samples. */
    int size; /**< Power-of-two FFT window length in samples. */
    int hsize; /**< FFT half-window length in samples. */
    int incount; /**< Next input capture position in samples. */
    asig_sample centroid; /**< Smoothed centroid frequency in Hz. */
    asig_sample *storage; /**< Owned contiguous FFT, window, and capture workspace. */
    asig_sample *inframe; /**< FFT input view into owned storage. */
    asig_sample *outframe; /**< FFT output view into owned storage. */
    asig_sample *input_buffer; /**< Overlapping analysis window view into owned storage. */
    asig_sample *window; /**< Hann coefficients view into owned storage. */
    asig_sample *twiddle[4]; /**< Prepared split-radix tables within storage. */
} asig_centroid;

/**
 * @brief Initialize an inactive, unregistered analyzer with zero history and unit arithmetic.
 *
 * Starts at 0 Hz with a half-window of zero history. Uses a Hann window, 50 percent overlap, and
 * exponential smoothing with equal old/new weights. FFT completion advances the processing sample
 * index to size / 2 + 1; skipped output positions retain their previous samples before arithmetic.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive processing block length in samples.
 * @param input Borrowed readable stream of at least frames samples; keep its owner alive.
 * @param size Requested FFT length; rounds up to a power of two at least frames and 2.
 * @param allocator Callbacks to copy, or NULL for the standard allocator; context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_centroid_init(
    asig_centroid *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int size,
    const asig_allocator *allocator
);

/**
 * @brief Initialize using a snapshot of effective server configuration without registering.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server whose effective rate and block length are copied.
 * @param input Borrowed readable stream matching the effective block length.
 * @param size Requested analysis length in samples, normalized as by the explicit initializer.
 * @param allocator Callbacks to copy, or NULL for the standard allocator.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_centroid_init_from_server(
    asig_centroid *self,
    const asig_server *server,
    const asig_stream *input,
    int size,
    const asig_allocator *allocator
);

/**
 * @brief Process one block and apply common arithmetic without allocating memory.
 * @param self Initialized analyzer with live input and arithmetic sources; direct calls ignore activity.
 */
void asig_centroid_process(asig_centroid *self);

/**
 * @brief Replace the borrowed audio input without changing history or held output.
 * @param self Initialized analyzer.
 * @param input Readable stream of at least base.bufsize samples, kept alive while connected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous connection.
 */
asig_status asig_centroid_set_input(asig_centroid *self, const asig_stream *input);

/**
 * @brief Unregister and free owned output and workspace; consumers must disconnect first.
 * @param self Initialized, zero-initialized, or failed-initialization state; NULL is accepted.
 */
void asig_centroid_destroy(asig_centroid *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_CENTROID_H
