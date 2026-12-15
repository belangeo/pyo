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

/** @file st_reverb.h
 * @brief Waveguide feedback-delay reverberation.
 */
#ifndef ASIG_ST_REVERB_H
#define ASIG_ST_REVERB_H

#include "object.h"
#include "multi_output.h"
#include "random.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Stereo reverb.
 *
 * Stereo reverb based on WGVerb (8 delay line FDN reverb). A mono input produces two audio streams,
 * left and right channels. Use a separate processor for each source channel. Position of the input
 * can be set with the `inpos` control. To achieve a stereo reverb, delay line lengths differ slightly
 * between channels. Pre-delay lengths and filter cutoffs also reflect the input position.
 *
 * Owns two stable raw channel descriptors through base; register only base.stream. Consumers borrow descriptors and
 * keep this producer alive. Revtime audio reads sample zero once per block; position, cutoff and mix audio read per
 * sample. Room edits preserve output addresses.
 * Keep storage stationary after initialization and serialize rendering, edits and destruction.
 *
 * Owned STReverb state with borrowed providers and optional shared RNG.
 */
typedef struct asig_st_reverb
{
    asig_multi_output base; /**< Owned output storage, dimensions and scheduling. */
    const asig_stream *input_stream; /**< Borrowed required input provider. */
    asig_sample first_ref_gain; /**< Linear early-reflection gain, initially 10^(-3/20). */
    asig_sample total_signal[2]; /**< Previous network junction sum, in signal amplitude units. */
    asig_sample delays[2][8]; /**< Nominal fractional delay lengths in samples. */
    long size[2][8]; /**< Active ring lengths in samples; each ring also has one interpolation guard. */
    int in_count[2][8]; /**< Next ring write positions, in samples. */
    asig_sample *buffer[2][8]; /**< Delay ring aliases into owned storage. */
    asig_sample *ref_buffer[13]; /**< Early-reflection ring aliases into owned storage. */
    int ref_size[13]; /**< Active early-reflection ring lengths in samples. */
    int ref_in_count[13]; /**< Early-reflection ring write positions, in samples. */
    asig_sample avg_time; /**< Mean nominal delay over both banks, in seconds. */
    asig_sample srfac; /**< Sample-precision ratio of processing rate to 44100 Hz. */
    asig_sample damp[2]; /**< Cached one-pole damping coefficient. */
    asig_sample last_freq; /**< Last cutoff frequency in Hz, initially zero. */
    asig_sample nyquist; /**< Cutoff limit at 0.49 times the sample rate, in Hz. */
    asig_sample last_inpos; /**< Last cached unit-interval source position, initially minus one. */
    asig_sample last_samples[2][8]; /**< Previous damped delay outputs. */
    asig_sample rnd[2][8]; /**< Current interpolated delay jitter, in samples. */
    asig_sample rnd_value[2][8]; /**< Current random jitter targets, in samples. */
    asig_sample rnd_old_value[2][8]; /**< Previous jitter targets, in samples. */
    asig_sample rnd_diff[2][8]; /**< Difference between target jitter values, in samples. */
    asig_sample rnd_time[2][8]; /**< Normalized modulation phases; initialized to one. */
    asig_sample rnd_time_inc[2][8]; /**< Normalized phase increments per sample. */
    asig_sample rnd_range[2][8]; /**< Full jitter ranges in samples. */
    asig_sample rnd_half_range[2][8]; /**< Half jitter ranges in samples. */
    asig_sample *buffer_streams; /**< Stable stereo planar output alias into base.samples. */
    asig_sample *input_buffer[2]; /**< Two dry panning scratch blocks within owned storage. */
    double inpos; /**< Scalar control; sample conversion occurs inside the selected kernel. */
    const asig_stream *inpos_stream; /**< Optional borrowed audio control. */
    double revtime; /**< Scalar control; sample conversion occurs inside the selected kernel. */
    const asig_stream *revtime_stream; /**< Optional borrowed audio control. */
    double cutoff; /**< Scalar control; sample conversion occurs inside the selected kernel. */
    const asig_stream *cutoff_stream; /**< Optional borrowed audio control. */
    double mix; /**< Scalar control; sample conversion occurs inside the selected kernel. */
    const asig_stream *mix_stream; /**< Optional borrowed audio control. */
    asig_sample *storage; /**< Owned delay lines and stereo scratch storage. */
    size_t storage_samples; /**< Total owned storage length in samples. */
    uint32_t seed; /**< Owned fallback RNG word, initially one. */
    uint32_t *random_state; /**< Optional borrowed shared RNG word. */
    void (*process)(struct asig_st_reverb *self); /**< Cached feedback or position/cutoff kernel. */
    void (*mix_process)(struct asig_st_reverb *self); /**< Cached scalar/audio wet-mix kernel. */
} asig_st_reverb;

/**
 * @brief Initialize silent, inactive, unregistered reverberation state.
 * Connect input before processing. Scalar defaults are inpos=0.5, revtime=0.5, cutoff=5000.0, mix=0.5.
 * @param self Uninitialized or destroyed stationary storage; failure is safe to destroy.
 * @param sample_rate Finite positive processing rate up to 100000000 Hz; every delay must be positive and fit int.
 * @param frames Positive fixed block length in samples; allocation products must fit size_t.
 * @param allocator Copied callbacks or NULL for defaults; retain their context until destruction.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid or unrepresentable dimensions, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_st_reverb_init(asig_st_reverb *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Snapshot the effective server configuration without registering a stream.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param server Initialized borrowed server; rate and block size are copied.
 * @param allocator Copied callbacks or NULL; context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid or unrepresentable dimensions, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_st_reverb_init_from_server(
    asig_st_reverb *self,
    const asig_server *server,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release owned output, delay and scratch buffers.
 * @param self Initialized, zero-initialized or destroyed object; NULL is accepted. Disconnect views first.
 */
void asig_st_reverb_destroy(asig_st_reverb *self);

/**
 * @brief Render one block without allocating or invoking host callbacks.
 * Unconnected input produces silence. Updates both raw channels without advancing views.
 * @param self Initialized object; providers and shared RNG word must remain live. Serialize all edits.
 */
void asig_st_reverb_process(asig_st_reverb *self);

/**
 * @brief Clear delay/filter output histories while retaining scheduling and controls.
 * Retains modulation phases, targets and cached damping. The main delay guard samples are retained;
 * early-reflection and scratch buffers are cleared.
 * @param self Initialized object; serialize this edit against processing.
 */
void asig_st_reverb_reset(asig_st_reverb *self);

/**
 * @brief Replace the input connection or scalar without clearing the tail.
 * @param self Initialized object with serialized access.
 * @param value Ignored for the required input stream.
 * @param source Required borrowed descriptor with at least base.bufsize samples; retain its provider until
 * replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous connection.
 */
asig_status asig_st_reverb_set_input(asig_st_reverb *self, double value, const asig_stream *source);

/**
 * @brief Replace the inpos connection or scalar without clearing the tail.
 * @param self Initialized object with serialized access.
 * @param value Scalar unit-interval value, clipped during processing when source is NULL; nonfinite values follow
 * sample arithmetic.
 * @param source Optional borrowed descriptor with at least base.bufsize samples; retain its provider until
 * replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous connection.
 */
asig_status asig_st_reverb_set_inpos(asig_st_reverb *self, double value, const asig_stream *source);

/**
 * @brief Replace the revtime connection or scalar without clearing the tail.
 * @param self Initialized object with serialized access.
 * @param value Scalar decay time in seconds, clamped to at least 0.01 when source is NULL; nonfinite values follow
 * sample arithmetic.
 * @param source Optional borrowed descriptor with at least base.bufsize samples; retain its provider until
 * replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous connection.
 */
asig_status asig_st_reverb_set_revtime(asig_st_reverb *self, double value, const asig_stream *source);

/**
 * @brief Replace the cutoff connection or scalar without clearing the tail.
 * @param self Initialized object with serialized access.
 * @param value Scalar cutoff in Hz when source is NULL; nonfinite values follow sample arithmetic.
 * @param source Optional borrowed descriptor with at least base.bufsize samples; retain its provider until
 * replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous connection.
 */
asig_status asig_st_reverb_set_cutoff(asig_st_reverb *self, double value, const asig_stream *source);

/**
 * @brief Replace the mix connection or scalar without clearing the tail.
 * @param self Initialized object with serialized access.
 * @param value Scalar unit-interval value, clipped during processing when source is NULL; nonfinite values follow
 * sample arithmetic.
 * @param source Optional borrowed descriptor with at least base.bufsize samples; retain its provider until
 * replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous connection.
 */
asig_status asig_st_reverb_set_mix(asig_st_reverb *self, double value, const asig_stream *source);

/**
 * @brief Connect explicit shared RNG state without consuming a draw.
 * @param self Initialized object; hosts serialize shared RNG access.
 * @param state Borrowed live word, or NULL to use the owned fallback word initialized to one.
 */
void asig_st_reverb_set_random_state(asig_st_reverb *self, uint32_t *state);

/**
 * @brief Change room scaling without allocating or changing output descriptor addresses.
 * Tail storage beyond the cleared prefix, current output blocks and damping cache are retained.
 * @param self Initialized object with serialized access.
 * @param room_size Finite room multiplier, clipped to [0.25,4]. Resets ring positions and modulation targets, and
 * clears the first two room units of each allocated line.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves state.
 */
asig_status asig_st_reverb_set_room_size(asig_st_reverb *self, asig_sample room_size);

/**
 * @brief Change early-reflection gain without clearing history.
 * @param self Initialized object.
 * @param decibels Gain in dB, converted to linear amplitude with 10^(dB/20); defaults to -3 dB.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT for NULL self.
 */
asig_status asig_st_reverb_set_first_ref_gain(asig_st_reverb *self, asig_sample decibels);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_ST_REVERB_H
