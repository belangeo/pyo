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

/** @file harmonizer.h
 * @brief Two overlapping windowed delay taps for pitch shifting with DC-blocked feedback.
 */
#ifndef ASIG_HARMONIZER_H
#define ASIG_HARMONIZER_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Generates harmonizing voices in synchrony with its audio input.
 *
 * Keep initialized storage at a stable address and serialize processing, edits and destruction.
 * Providers and their owners must outlive connections. Scalar defaults are -7 semitones and zero feedback.
 * Feedback clips to [0,1]; NaN audio values propagate through the delay line. A positive window of at most
 * one second controls tap separation. Phase normalization keeps extreme transposition controls index-safe.
 * Stop/play retains history. Reset clears only the delay line, retaining phase and DC-blocker memories.
 *
 * Owned pitch shifter with borrowed input and control streams.
 */
typedef struct asig_harmonizer
{
    asig_object base; /**< Owned output, arithmetic, stream and configuration snapshot. */
    void (*process)(struct asig_harmonizer *self); /**< Cached scalar/audio kernel. */
    const asig_stream *input; /**< Borrowed readable audio input. */
    double transpo; /**< Scalar transposition in semitones, initially -7. */
    const asig_stream *transpo_stream; /**< Optional borrowed per-sample transposition. */
    double feedback; /**< Scalar feedback fraction, initially zero. */
    const asig_stream *feedback_stream; /**< Optional borrowed per-sample feedback. */
    asig_sample winsize; /**< Window duration in seconds, initially 0.1 at sample precision. */
    asig_sample pointer_pos; /**< Window phase, initially one. */
    asig_sample x1; /**< Previous output sample for the feedback DC blocker. */
    asig_sample y1; /**< Previous DC-blocked feedback sample. */
    int in_count; /**< Next write position in the delay line. */
    asig_sample *buffer; /**< Owned one-second delay line and interpolation padding. */
    size_t buffer_samples; /**< Allocated sample count including interpolation padding. */
} asig_harmonizer;

/**
 * @brief Initialize an inactive, unregistered pitch shifter with a silent delay line.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite rate in Hz, at least 1 and below INT_MAX - 2; delay allocation must fit size_t.
 * @param frames Positive processing block length in samples.
 * @param input Borrowed readable stream of at least frames samples; its owner outlives the connection.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid configuration/input, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_harmonizer_init(
    asig_harmonizer *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Initialize using an effective server configuration snapshot without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; later configuration changes do not reconfigure self.
 * @param input Borrowed readable stream with at least the effective block length; owner outlives the connection.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_harmonizer_init_from_server(
    asig_harmonizer *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Unregister the stream and free owned storage; consumers must disconnect first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_harmonizer_destroy(asig_harmonizer *self);

/**
 * @brief Process one block, then apply native arithmetic without allocating or calling the host.
 * @param self Initialized processor with live providers; serialize access with all edits.
 */
void asig_harmonizer_process(asig_harmonizer *self);

/**
 * @brief Replace the input without resetting the delay or feedback state.
 * @param self Initialized processor.
 * @param input Borrowed readable stream with at least base.bufsize samples; owner outlives the connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the input.
 */
asig_status asig_harmonizer_set_input(asig_harmonizer *self, const asig_stream *input);

/**
 * @brief Set a scalar or per-sample control without clearing playback state.
 * @param self Initialized processor.
 * @param value Transposition in semitones relative to input pitch. Finite and nonfinite values are accepted; nonfinite phases restart at zero. Used only when source is NULL; stored as double until processing.
 * @param source Optional borrowed readable stream with at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the scalar and connection.
 */
asig_status asig_harmonizer_set_transpo(asig_harmonizer *self, double value, const asig_stream *source);

/**
 * @brief Set a scalar or per-sample control without clearing playback state.
 * @param self Initialized processor.
 * @param value Feedback fraction, clipped to [0,1] during processing; NaN propagates. Used only when source is NULL; stored as double until processing.
 * @param source Optional borrowed readable stream with at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the scalar and connection.
 */
asig_status asig_harmonizer_set_feedback(asig_harmonizer *self, double value, const asig_stream *source);

/**
 * @brief Set the window duration without clearing delay, phase or feedback history.
 * @param self Initialized processor.
 * @param seconds Finite duration in (0,1] seconds, converted to sample precision and required to remain positive.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the duration.
 */
asig_status asig_harmonizer_set_winsize(asig_harmonizer *self, double seconds);

/**
 * @brief Clear the delay line while retaining output, phase, write position and DC-blocker memories.
 * @param self Initialized processor; scheduling and controls remain unchanged.
 */
void asig_harmonizer_reset(asig_harmonizer *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_HARMONIZER_H
