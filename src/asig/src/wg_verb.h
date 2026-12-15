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

/** @file wg_verb.h
 * @brief Waveguide feedback-delay reverberation.
 */
#ifndef ASIG_WG_VERB_H
#define ASIG_WG_VERB_H

#include "object.h"
#include "multi_output.h"
#include "random.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief 8 delay lines mono FDN reverb.
 *
 * 8 delay lines FDN reverb, with feedback matrix based upon physical modeling scattering junction of 8
 * lossless waveguides of equal characteristic impedance.
 *
 * Owns an eight-line feedback delay network with borrowed input and audio controls. All audio controls read per
 * sample. Feedback and mix clip to [0,1]; cutoff follows sample math without clipping.
 * Keep storage stationary after initialization and serialize rendering, edits and destruction.
 *
 * Owned WGVerb state with borrowed providers and optional shared RNG.
 */
typedef struct asig_wg_verb
{
    asig_object base; /**< Owned output storage, dimensions and scheduling. */
    const asig_stream *input_stream; /**< Borrowed required input provider. */
    asig_sample total_signal; /**< Previous network junction sum, in signal amplitude units. */
    asig_sample delays[8]; /**< Nominal fractional delay lengths in samples. */
    long size[8]; /**< Active ring lengths in samples; each ring also has one interpolation guard. */
    int in_count[8]; /**< Next ring write positions, in samples. */
    asig_sample *buffer[8]; /**< Delay ring aliases into owned storage. */
    asig_sample damp; /**< Cached one-pole damping coefficient. */
    asig_sample last_freq; /**< Last cutoff frequency in Hz, initially zero. */
    asig_sample last_samples[8]; /**< Previous damped delay outputs. */
    asig_sample rnd[8]; /**< Current interpolated delay jitter, in samples. */
    asig_sample rnd_value[8]; /**< Current random jitter targets, in samples. */
    asig_sample rnd_old_value[8]; /**< Previous jitter targets, in samples. */
    asig_sample rnd_diff[8]; /**< Difference between target jitter values, in samples. */
    asig_sample rnd_time[8]; /**< Normalized modulation phases; initialized to one. */
    asig_sample rnd_time_inc[8]; /**< Normalized phase increments per sample. */
    asig_sample rnd_range[8]; /**< Full jitter ranges in samples. */
    asig_sample rnd_half_range[8]; /**< Half jitter ranges in samples. */
    double feedback; /**< Scalar control; sample conversion occurs inside the selected kernel. */
    const asig_stream *feedback_stream; /**< Optional borrowed audio control. */
    double cutoff; /**< Scalar control; sample conversion occurs inside the selected kernel. */
    const asig_stream *cutoff_stream; /**< Optional borrowed audio control. */
    double mix; /**< Scalar control; sample conversion occurs inside the selected kernel. */
    const asig_stream *mix_stream; /**< Optional borrowed audio control. */
    asig_sample *storage; /**< Owned delay lines and stereo scratch storage. */
    size_t storage_samples; /**< Total owned storage length in samples. */
    uint32_t seed; /**< Owned fallback RNG word, initially one. */
    uint32_t *random_state; /**< Optional borrowed shared RNG word. */
    void (*process)(struct asig_wg_verb *self); /**< Cached feedback or position/cutoff kernel. */
    void (*mix_process)(struct asig_wg_verb *self); /**< Cached scalar/audio wet-mix kernel. */
} asig_wg_verb;

/**
 * @brief Initialize silent, inactive, unregistered reverberation state.
 * Connect input before processing. Scalar defaults are feedback=0.5, cutoff=5000.0, mix=0.5.
 * @param self Uninitialized or destroyed stationary storage; failure is safe to destroy.
 * @param sample_rate Finite positive processing rate up to 100000000 Hz; every delay must be positive and fit int.
 * @param frames Positive fixed block length in samples; allocation products must fit size_t.
 * @param allocator Copied callbacks or NULL for defaults; retain their context until destruction.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid or unrepresentable dimensions, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_wg_verb_init(asig_wg_verb *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Snapshot the effective server configuration without registering a stream.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param server Initialized borrowed server; rate and block size are copied.
 * @param allocator Copied callbacks or NULL; context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid or unrepresentable dimensions, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_wg_verb_init_from_server(
    asig_wg_verb *self,
    const asig_server *server,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release owned output, delay and scratch buffers.
 * @param self Initialized, zero-initialized or destroyed object; NULL is accepted. Disconnect views first.
 */
void asig_wg_verb_destroy(asig_wg_verb *self);

/**
 * @brief Render one block without allocating or invoking host callbacks.
 * Unconnected input produces silence. Applies cached output arithmetic after the wet/dry mix.
 * @param self Initialized object; providers and shared RNG word must remain live. Serialize all edits.
 */
void asig_wg_verb_process(asig_wg_verb *self);

/**
 * @brief Clear delay/filter output histories while retaining scheduling and controls.
 * Retains modulation phases, targets and cached damping. Main ring guard samples are cleared.
 * @param self Initialized object; serialize this edit against processing.
 */
void asig_wg_verb_reset(asig_wg_verb *self);

/**
 * @brief Replace the input connection or scalar without clearing the tail.
 * @param self Initialized object with serialized access.
 * @param value Ignored for the required input stream.
 * @param source Required borrowed descriptor with at least base.bufsize samples; retain its provider until
 * replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous connection.
 */
asig_status asig_wg_verb_set_input(asig_wg_verb *self, double value, const asig_stream *source);

/**
 * @brief Replace the feedback connection or scalar without clearing the tail.
 * @param self Initialized object with serialized access.
 * @param value Scalar unit-interval value, clipped during processing when source is NULL; nonfinite values follow
 * sample arithmetic.
 * @param source Optional borrowed descriptor with at least base.bufsize samples; retain its provider until
 * replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous connection.
 */
asig_status asig_wg_verb_set_feedback(asig_wg_verb *self, double value, const asig_stream *source);

/**
 * @brief Replace the cutoff connection or scalar without clearing the tail.
 * @param self Initialized object with serialized access.
 * @param value Scalar cutoff in Hz when source is NULL; nonfinite values follow sample arithmetic.
 * @param source Optional borrowed descriptor with at least base.bufsize samples; retain its provider until
 * replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous connection.
 */
asig_status asig_wg_verb_set_cutoff(asig_wg_verb *self, double value, const asig_stream *source);

/**
 * @brief Replace the mix connection or scalar without clearing the tail.
 * @param self Initialized object with serialized access.
 * @param value Scalar unit-interval value, clipped during processing when source is NULL; nonfinite values follow
 * sample arithmetic.
 * @param source Optional borrowed descriptor with at least base.bufsize samples; retain its provider until
 * replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous connection.
 */
asig_status asig_wg_verb_set_mix(asig_wg_verb *self, double value, const asig_stream *source);

/**
 * @brief Connect explicit shared RNG state without consuming a draw.
 * @param self Initialized object; hosts serialize shared RNG access.
 * @param state Borrowed live word, or NULL to use the owned fallback word initialized to one.
 */
void asig_wg_verb_set_random_state(asig_wg_verb *self, uint32_t *state);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_WG_VERB_H
