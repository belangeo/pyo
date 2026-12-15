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

/** @file xnoise_midi.h
 * @brief XnoiseMidi native generator.
 */
#ifndef ASIG_XNOISE_MIDI_H
#define ASIG_XNOISE_MIDI_H

#include "object.h"
#include "server.h"
#include "random.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief X-class midi notes pseudo-random generator.
 *
 * XnoiseMidi implements a few of the most common noise distributions. Each distribution generates
 * integer values in the range defined with `mrange` parameter and output can be scaled on midi notes,
 * hertz or transposition factor.
 *
 * Keep initialized storage stationary and serialize rendering, edits and shared RNG access.
 * Initialization leaves the stream inactive and unregistered. Processing allocates nothing and
 * calls no host code. Connected source/RNG owners must outlive their connections; stop/play retains
 * generator history until explicitly reset.
 * Distribution parameters are dimensionless. Types 0-3 ignore x1/x2. Types 4-6 use
 * x1 as slope/bandwidth, type 7 as Cauchy bandwidth. Types 8/9 use x1 for location
 * and x2 for shape/bandwidth. Type 10 uses x1 for Poisson gravity and x2 for range
 * scaling. Types 11/12 use x1 for the walker maximum and x2 for maximum step.
 * Changing type retains Poisson, walker and recorded-loop histories.
 *
 * XnoiseMidi with owned output/state and borrowed live audio controls.
 */
typedef struct asig_xnoise_midi
{
    asig_object base; /**< Owned audio buffer, arithmetic and scheduler. */
    double x1; /**< Scalar parameter before sample conversion. */
    const asig_stream *x1_stream; /**< Borrowed optional audio control. */
    double x2; /**< Scalar parameter before sample conversion. */
    const asig_stream *x2_stream; /**< Borrowed optional audio control. */
    double freq; /**< Scalar parameter before sample conversion. */
    const asig_stream *freq_stream; /**< Borrowed optional audio control. */
    int scale; /**< Output scale: MIDI note, Hz or transposition ratio. */
    asig_sample xx1; /**< Sampled first distribution parameter. */
    asig_sample xx2; /**< Sampled second distribution parameter. */
    int range_min; /**< MIDI mapping lower endpoint. */
    int range_max; /**< MIDI mapping upper endpoint. */
    int central_key; /**< Integer MIDI midpoint used for transposition ratios. */
    int type; /**< Selected distribution index in [0,12]. */
    asig_sample value; /**< Current held value or interpolation target. */
    asig_sample time; /**< Polling phase, advanced before checking for one wrap per sample. */
    asig_sample last_poisson_x1; /**< First parameter used to prepare the current Poisson table. */
    int poisson_tab; /**< Number of initialized Poisson table entries. */
    asig_sample poisson_buffer[2000]; /**< Owned truncated Poisson distribution table. */
    asig_sample walker_value; /**< Current reflected random-walk value. */
    asig_sample loop_buffer[15]; /**< Owned random-walk segment storage. */
    int loop_choice; /**< Zero while recording a segment, one while replaying it. */
    int loop_count_play; /**< Number of completed segment replays. */
    int loop_time; /**< Current segment replay position. */
    int loop_count_rec; /**< Number of recorded segment values. */
    int loop_len; /**< Prepared segment length in [3,12]. */
    int loop_stop; /**< Number of segment replays before recording again. */
    asig_sample (*type_func_ptr)(struct asig_xnoise_midi *self); /**< Cached distribution kernel. */
    uint32_t seed; /**< Owned fallback RNG word, initialized to one. */
    uint32_t *random_state; /**< Optional borrowed shared RNG word. */
    void (*process)(struct asig_xnoise_midi *self); /**< Cached scalar/audio generation kernel. */
} asig_xnoise_midi;

/**
 * @brief Initialize fixed-rate audio state and default controls; failure leaves storage safe to destroy.
 * Defaults: x1=0.5, x2=0.5, freq=1. Distribution defaults to uniform; initialization consumes one loop-length RNG word. The default scale is MIDI notes with range [0,127] and ratio midpoint 64; explicit set_range recomputes the integer midpoint.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive sample rate in Hz.
 * @param frames Positive block length in samples.
 * @param random_state Optional borrowed shared RNG word, kept alive while connected; NULL selects the owned fallback word.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY. Failed initialization consumes no shared RNG words.
 */
asig_status asig_xnoise_midi_init(
    asig_xnoise_midi *self,
    double sample_rate,
    int frames,
    uint32_t *random_state,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from the effective server rate/block snapshot without registering the object.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param server Initialized server whose effective rate and block size are copied.
 * @param random_state Optional borrowed shared RNG word, kept alive while connected; NULL selects the owned fallback word.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY. Failed initialization consumes no shared RNG words.
 */
asig_status asig_xnoise_midi_init_from_server(
    asig_xnoise_midi *self,
    const asig_server *server,
    uint32_t *random_state,
    const asig_allocator *allocator
);

/**
 * @brief Generate a block and apply configured arithmetic without allocation or host callbacks.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 */
void asig_xnoise_midi_process(asig_xnoise_midi *self);

/**
 * @brief Unregister and release owned buffers after consumers disconnect.
 * @param self Initialized, zeroed or destroyed storage; NULL/repeated calls are accepted.
 */
void asig_xnoise_midi_destroy(asig_xnoise_midi *self);

/**
 * @brief Select scalar or sample-rate control without resetting generator history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param value First distribution parameter, interpreted according to type 0–12. Finite sample-representable scalar, used only when source is NULL.
 * @param source Optional borrowed readable audio control of at least base.bufsize samples; keep provider alive until disconnected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous settings and RNG state.
 */
asig_status asig_xnoise_midi_set_x1(asig_xnoise_midi *self, double value, const asig_stream *source);

/**
 * @brief Select scalar or sample-rate control without resetting generator history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param value Second distribution parameter, interpreted according to type 0–12. Finite sample-representable scalar, used only when source is NULL.
 * @param source Optional borrowed readable audio control of at least base.bufsize samples; keep provider alive until disconnected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous settings and RNG state.
 */
asig_status asig_xnoise_midi_set_x2(asig_xnoise_midi *self, double value, const asig_stream *source);

/**
 * @brief Select scalar or sample-rate control without resetting generator history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param value Polling frequency in Hz; one wrap/update at most per sample, including rates above sample_rate. Finite sample-representable scalar, used only when source is NULL.
 * @param source Optional borrowed readable audio control of at least base.bufsize samples; keep provider alive until disconnected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous settings and RNG state.
 */
asig_status asig_xnoise_midi_set_freq(asig_xnoise_midi *self, double value, const asig_stream *source);

/**
 * @brief Replace the RNG connection without drawing or resetting history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param state Optional borrowed shared word; NULL restores the owned fallback state without reseeding it.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous settings and RNG state.
 */
asig_status asig_xnoise_midi_set_random_state(asig_xnoise_midi *self, uint32_t *state);

/**
 * @brief Restore constructor timing and distribution history, consuming one loop-length RNG word.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 */
void asig_xnoise_midi_reset(asig_xnoise_midi *self);

/**
 * @brief Choose a distribution without resetting its histories or drawing random words.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param type Distribution: 0 uniform, 1/2 min/max linear, 3 triangle, 4/5 exponential, 6 biexponential, 7 Cauchy, 8 Weibull, 9 Gaussian, 10 Poisson, 11 walker, 12 loop segment.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous settings and RNG state.
 */
asig_status asig_xnoise_midi_set_type(asig_xnoise_midi *self, int type);

/**
 * @brief Select MIDI-note, Hz or transposition-ratio output without changing the held random value.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param scale Zero MIDI note, one Hz, two ratio; other selections fail.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous settings and RNG state.
 */
asig_status asig_xnoise_midi_set_scale(asig_xnoise_midi *self, int scale);

/**
 * @brief Set the MIDI endpoints and their integer midpoint without drawing or resetting history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param minimum Lower MIDI endpoint; endpoint difference and sum must fit int. Descending/extended ranges are supported.
 * @param maximum Upper MIDI endpoint; resulting notes are clipped to [0,127] before scale conversion.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous settings and RNG state.
 */
asig_status asig_xnoise_midi_set_range(asig_xnoise_midi *self, int minimum, int maximum);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_XNOISE_MIDI_H
