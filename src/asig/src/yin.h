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

/** @file yin.h
 * @brief Native yin analysis with owned stream and borrowed audio input.
 */
#ifndef ASIG_YIN_H
#define ASIG_YIN_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Pitch tracker using the Yin algorithm.
 *
 * Pitch tracker using the Yin algorithm based on the implementation in C of aubio. This algorithm was
 * developed by A. de Cheveigne and H. Kawahara and published in
 *
 * de Cheveigne, A., Kawahara, H. (2002) 'YIN, a fundamental frequency estimator for speech and music',
 * J. Acoust. Soc. Am. 111, 1917-1930.
 *
 * The audio output of the object is the estimated frequency, in Hz, of the input sound.
 *
 * Input and arithmetic sources are borrowed and must outlive their connections. Hosts serialize
 * processing, setters and destruction. Use the common base API for arithmetic and scheduling.
 *
 * Owned yin processor; do not copy or move initialized instances.
 */
typedef struct
{
    asig_object base; /**< Owned stream, output, arithmetic and configuration. */
    const asig_stream *input; /**< Borrowed readable block of at least base.bufsize samples. */
    int winsize; /**< Even analysis window length in samples. */
    int halfsize; /**< Half-window length in samples. */
    int input_count; /**< Next input capture position in samples. */
    asig_sample *input_buffer; /**< Owned filtered-input analysis window. */
    asig_sample *yin_buffer; /**< Owned normalized difference workspace. */
    asig_sample tolerance; /**< Normalized difference acceptance threshold. */
    asig_sample pitch; /**< Held detected pitch in Hz. */
    asig_sample minfreq; /**< Exclusive lower accepted pitch in Hz. */
    asig_sample maxfreq; /**< Exclusive upper accepted pitch in Hz. */
    asig_sample cutoff; /**< Lowpass cutoff control in Hz. */
    asig_sample last_cutoff; /**< Cached cutoff used to compute the coefficient, in Hz. */
    asig_sample y1; /**< Previous lowpass output sample. */
    asig_sample c2; /**< Cached lowpass feedback coefficient. */
} asig_yin;

/**
 * @brief Initialize an inactive, unregistered analyzer with zero history and unit arithmetic.
 *
 * Starts with held pitch 0 Hz, tolerance 0.15, accepted range (40, 1000) Hz and input cutoff 1000 Hz.
 * Pitch updates at the end of each analysis window and holds between updates. Silence holds the previous
 * accepted pitch. The cumulative difference normalization resets once per processing block.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive processing block length in samples.
 * @param input Borrowed readable stream of at least frames samples; keep its owner alive.
 * @param winsize Even window length of at least 2; odd lengths round up. Defaults use 1024.
 * @param allocator Callbacks to copy, or NULL for the standard allocator; context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_yin_init(
    asig_yin *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int winsize,
    const asig_allocator *allocator
);

/**
 * @brief Initialize using a snapshot of effective server configuration without registering.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server whose effective rate and block length are copied.
 * @param input Borrowed readable stream matching the effective block length.
 * @param winsize Requested analysis length in samples, normalized as by the explicit initializer.
 * @param allocator Callbacks to copy, or NULL for the standard allocator.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_yin_init_from_server(
    asig_yin *self,
    const asig_server *server,
    const asig_stream *input,
    int winsize,
    const asig_allocator *allocator
);

/**
 * @brief Process one block and apply common arithmetic without allocating memory.
 * @param self Initialized analyzer with live input and arithmetic sources; direct calls ignore activity.
 */
void asig_yin_process(asig_yin *self);

/**
 * @brief Replace the borrowed audio input without changing history or held output.
 * @param self Initialized analyzer.
 * @param input Readable stream of at least base.bufsize samples, kept alive while connected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous connection.
 */
asig_status asig_yin_set_input(asig_yin *self, const asig_stream *input);

/**
 * @brief Unregister and free owned output and workspace; consumers must disconnect first.
 * @param self Initialized, zero-initialized, or failed-initialization state; NULL is accepted.
 */
void asig_yin_destroy(asig_yin *self);

/**
 * @brief Set detection tolerance without resetting capture or the held pitch.
 * @param self Initialized tracker.
 * @param value Finite tolerance; values outside the usual [0, 1] interval are accepted.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid values preserve state.
 */
asig_status asig_yin_set_tolerance(asig_yin *self, double value);

/**
 * @brief Set the minimum accepted frequency without resetting capture or the held pitch.
 * @param self Initialized tracker.
 * @param value Finite minimum frequency in Hz; candidates must be strictly greater.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid values preserve state.
 */
asig_status asig_yin_set_minfreq(asig_yin *self, double value);

/**
 * @brief Set the maximum accepted frequency without resetting capture or the held pitch.
 * @param self Initialized tracker.
 * @param value Finite maximum frequency in Hz; candidates must be strictly less.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid values preserve state.
 */
asig_status asig_yin_set_maxfreq(asig_yin *self, double value);

/**
 * @brief Set lowpass cutoff without resetting filter history.
 * @param self Initialized tracker.
 * @param value Finite cutoff in Hz; processing clamps it to [1, sample_rate / 2].
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid values preserve state.
 */
asig_status asig_yin_set_cutoff(asig_yin *self, double value);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_YIN_H
