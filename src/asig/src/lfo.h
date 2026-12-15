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

/** @file lfo.h
 * @brief Eight-waveform oscillator with scalar/audio frequency, sharpness and explicit shared random state.
 */
#ifndef ASIG_LFO_H
#define ASIG_LFO_H

#include "object.h"
#include "server.h"
#include "random.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Available oscillator waveforms. */
typedef enum
{
    ASIG_LFO_SAW_UP = 0, /**< Rising saw. */
    ASIG_LFO_SAW_DOWN = 1, /**< Falling saw. */
    ASIG_LFO_SQUARE = 2, /**< Rounded square. */
    ASIG_LFO_TRIANGLE = 3, /**< Triangle with adjustable sharpness. */
    ASIG_LFO_PULSE = 4, /**< Positive pulse. */
    ASIG_LFO_BIPOLAR_PULSE = 5, /**< Positive and negative pulses. */
    ASIG_LFO_SAMPLE_HOLD = 6, /**< Random held values with adjustable transitions. */
    ASIG_LFO_MODULATED_SINE = 7 /**< Sine with internal amplitude modulation. */
} asig_lfo_waveform;

/**
 * @brief Band-limited Low Frequency Oscillator with different wave shapes.
 *
 * Keep initialized storage stable and serialize all access, including shared RNG draws. Providers and RNG
 * owners outlive their connections. Frequency defaults to 100 Hz and sharpness to 0.5; kernels clip frequency
 * to [0.00001,sample_rate/4] and sharpness to [0,1] using sample-precision comparisons. Reset clears the three
 * phases while retaining held random values, output, controls and scheduling. Stop/play retains all history.
 * NaN controls may propagate into phase/output; integer sample counts use bounded conversion.
 *
 * Owned oscillator borrowing control streams and an optional shared RNG word.
 */
typedef struct asig_lfo
{
    asig_object base; /**< Owned output, scheduling, arithmetic and configuration snapshot. */
    void (*process)(struct asig_lfo *self); /**< Cached scalar/audio generation kernel. */
    double freq; /**< Scalar frequency in Hz, initially 100. */
    const asig_stream *freq_stream; /**< Optional borrowed per-sample frequency control. */
    double sharp; /**< Scalar sharpness fraction, initially 0.5. */
    const asig_stream *sharp_stream; /**< Optional borrowed per-sample sharpness control. */
    int wavetype; /**< Waveform index from zero through seven. */
    asig_sample one_over_sr; /**< Reciprocal sample rate in seconds. */
    asig_sample one_over_pi_over_two; /**< Normalization factor 2/pi. */
    asig_sample sr_over_four; /**< Maximum frequency in Hz. */
    asig_sample sr_over_eight; /**< Harmonic limit factor in Hz. */
    asig_sample pointer_pos; /**< Main oscillator phase in cycles. */
    asig_sample sah_pointer_pos; /**< Sample/hold transition phase. */
    asig_sample sah_current_value; /**< Current held random value. */
    asig_sample sah_last_value; /**< Previous held random value. */
    asig_sample mod_pointer_pos; /**< Internal sine modulation phase in cycles. */
    uint32_t *random_state; /**< Borrowed shared state word; NULL disables draws and supplies zero words. */
} asig_lfo;

/**
 * @brief Initialize an inactive, unregistered oscillator with default controls and zero phases.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz with finite positive sample-precision rate and reciprocal.
 * @param frames Positive block length in samples; output allocation must fit size_t.
 * @param waveform Waveform index zero through seven, as listed in asig_lfo_waveform.
 * @param random_state Borrowed initialized RNG word; one draw initializes both held values on success. NULL sets both to zero without drawing.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY. Failed initialization consumes no random draws.
 */
asig_status asig_lfo_init(
    asig_lfo *self,
    double sample_rate,
    int frames,
    int waveform,
    uint32_t *random_state,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from an effective server configuration snapshot without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; subsequent configuration changes do not reconfigure self.
 * @param waveform Waveform index zero through seven.
 * @param random_state Borrowed initialized RNG word; one draw initializes held values on success, or NULL for zero values without drawing.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy and consumes no random draws.
 */
asig_status asig_lfo_init_from_server(
    asig_lfo *self,
    const asig_server *server,
    int waveform,
    uint32_t *random_state,
    const asig_allocator *allocator
);

/**
 * @brief Process one block with cached control dispatch, then apply arithmetic without allocation or host calls.
 * @param self Initialized oscillator with live providers; serialize access with all edits and shared RNG draws.
 */
void asig_lfo_process(asig_lfo *self);

/**
 * @brief Unregister and release owned output; consumers must disconnect first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_lfo_destroy(asig_lfo *self);

/**
 * @brief Reset main, sample/hold-transition and internal modulation phases to zero.
 * @param self Initialized oscillator. Held values, output, controls, RNG word and scheduling remain unchanged.
 */
void asig_lfo_reset(asig_lfo *self);

/**
 * @brief Change waveform while retaining all oscillator and held-value history.
 * @param self Initialized oscillator.
 * @param waveform Waveform index zero through seven.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the waveform.
 */
asig_status asig_lfo_set_type(asig_lfo *self, int waveform);

/**
 * @brief Connect shared RNG state and initialize both held values without resetting phases.
 * @param self Initialized oscillator; host serializes all RNG access.
 * @param random_state Borrowed initialized state word; one uniform draw initializes both held values. NULL disconnects and sets them to zero without drawing.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves held values, connection and RNG word.
 */
asig_status asig_lfo_set_random_state(asig_lfo *self, uint32_t *random_state);

/**
 * @brief Set a scalar or per-sample control while retaining oscillator history.
 * @param self Initialized oscillator.
 * @param value Frequency in Hz; kernels clip each scalar/audio sample to the supported range. Used only for NULL source and stored as double until processing.
 * @param source Optional borrowed readable block of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_lfo_set_freq(asig_lfo *self, double value, const asig_stream *source);

/**
 * @brief Set a scalar or per-sample control while retaining oscillator history.
 * @param self Initialized oscillator.
 * @param value Sharpness fraction; kernels clip scalar/audio samples to [0,1]. Used only for NULL source and stored as double until processing.
 * @param source Optional borrowed readable block of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_lfo_set_sharp(asig_lfo *self, double value, const asig_stream *source);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_LFO_H
