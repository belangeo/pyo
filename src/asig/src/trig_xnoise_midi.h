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

/** @file trig_xnoise_midi.h
 * @brief Native TrigXnoiseMidi processing and ownership.
 */
#ifndef ASIG_TRIG_XNOISE_MIDI_H
#define ASIG_TRIG_XNOISE_MIDI_H

#include "object.h"
#include "random.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Triggered X-class midi notes pseudo-random generator.
 *
 * Xnoise implements a few of the most common noise distributions. A new value is generated each time the
 * object receive a trigger in input. Each distribution generates integer values in the range defined
 * with `mrange` parameter and output can be scaled on midi notes, hertz or transposition factor.
 *
 * Types 0-3 ignore distribution controls. Types 4-6 use x1 as slope/bandwidth; type 7 uses x1
 * as Cauchy bandwidth. Types 8/9 use x1 for location and x2 for shape/bandwidth. Type 10 uses
 * x1 for Poisson gravity and x2 for range scaling. Types 11/12 use x1 as walker maximum and
 * x2 as maximum step. Scalar controls are sampled at block start; audio controls latch on
 * exact triggers. Distribution kernels may clamp sampled controls until they are resampled.
 * Changing type preserves Poisson/walker/recorded-segment histories.
 *
 * Owns TrigXnoiseMidi state; borrowed stream/RNG owners must outlive connections.
 */
typedef struct asig_trig_xnoise_midi
{
    asig_object base; /**< Owned scheduling, output and arithmetic. */
    const asig_stream *input_stream; /**< Borrowed trigger/source block; owner must outlive connection. */
    int scale; /**< MIDI mapping mode: zero notes, one Hz, two transposition ratios. */
    int range_min; /**< First MIDI mapping endpoint; output notes are clipped to [0,127]. */
    int range_max; /**< Second MIDI mapping endpoint; either order is accepted. */
    int central_key; /**< Integer midpoint of the configured MIDI range. */
    asig_sample xx1; /**< Sampled first distribution control; kernels may clamp it until resampled. */
    asig_sample xx2; /**< Sampled second distribution control; kernels may clamp it until resampled. */
    int type; /**< Distribution ID in [0,12]; change through set_type. */
    asig_sample value; /**< Held value or most recently selected target, in signal units. */
    asig_sample last_poisson_x1; /**< First control used to prepare the current Poisson table. */
    int poisson_tab; /**< Number of initialized entries in poisson_buffer. */
    asig_sample poisson_buffer[2000]; /**< Owned bounded Poisson distribution lookup table. */
    asig_sample walker_value; /**< Current reflected random-walk amplitude. */
    asig_sample loop_buffer[15]; /**< Owned recorded random-walk segment. */
    int loop_choice; /**< Zero records a segment; one replays it. */
    int loop_count_play; /**< Number of completed segment replays. */
    int loop_time; /**< Current recorded-segment replay index. */
    int loop_count_rec; /**< Number of values recorded in the current segment. */
    int loop_len; /**< Prepared random-walk segment length in [3,12]. */
    int loop_stop; /**< Number of segment replays before recording again. */
    double x1; /**< Scalar x1 control, sampled at processing precision. */
    const asig_stream *x1_stream; /**< Optional borrowed audio x1 control. */
    double x2; /**< Scalar x2 control, sampled at processing precision. */
    const asig_stream *x2_stream; /**< Optional borrowed audio x2 control. */
    uint32_t seed; /**< Owned fallback RNG word, initially one. */
    uint32_t *random_state; /**< Optional borrowed RNG word; serialize shared access. */
    asig_sample (*type_func_ptr)(struct asig_trig_xnoise_midi *self); /**< Selected distribution kernel. */
    void (*process)(struct asig_trig_xnoise_midi *self); /**< Cached scalar/audio generation kernel. */
} asig_trig_xnoise_midi;

/**
 * @brief Initialize an inactive, unregistered processor with default controls.
 * Defaults: type zero, x1=x2=0.5, note output, range [0,127], midpoint 64 and held value zero. Initialization draws one fallback loop-length word.
 * Connect required input streams and configure required lists before processing. Serialize access with rendering.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive rate in Hz, snapshotted for processing and scheduling.
 * @param frames Positive fixed processing block length in samples.
 * @param allocator Copied callbacks or NULL for default; may point inside self. Context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_trig_xnoise_midi_init(
    asig_trig_xnoise_midi *self,
    double sample_rate,
    int frames,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from the effective server rate/block snapshot without registering the stream.
 * @param self Uninitialized or destroyed storage; failed initialization is safe to destroy.
 * @param server Initialized server whose effective configuration is copied; no ownership is taken.
 * @param allocator Copied callbacks or NULL for default; context must outlive self and may point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_trig_xnoise_midi_init_from_server(
    asig_trig_xnoise_midi *self,
    const asig_server *server,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release owned buffers; borrowed providers remain unchanged.
 * @param self Initialized, zero-initialized or destroyed object; NULL is accepted.
 */
void asig_trig_xnoise_midi_destroy(asig_trig_xnoise_midi *self);

/**
 * @brief Render one complete block and apply current output arithmetic.
 * Events are exact samples equal to one. Rendering allocates no storage. No host callback is invoked.
 * @param self Initialized object with live compatible connections; serialize edits with processing.
 */
void asig_trig_xnoise_midi_process(asig_trig_xnoise_midi *self);

/**
 * @brief Replace the input connection or scalar control without resetting history.
 * @param self Initialized processor; serialize edits with rendering.
 * @param value Ignored for a required source connection.
 * @param source Required borrowed stream with at least base.bufsize samples.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves existing state.
 */
asig_status asig_trig_xnoise_midi_set_input(asig_trig_xnoise_midi *self, double value, const asig_stream *source);

/**
 * @brief Replace the x1 connection or scalar control without resetting history.
 * @param self Initialized processor; serialize edits with rendering.
 * @param value Finite scalar control; used when source is NULL. Dimensionless.
 * @param source Optional borrowed compatible control; NULL selects the scalar. Keep provider alive until replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves existing state.
 */
asig_status asig_trig_xnoise_midi_set_x1(asig_trig_xnoise_midi *self, double value, const asig_stream *source);

/**
 * @brief Replace the x2 connection or scalar control without resetting history.
 * @param self Initialized processor; serialize edits with rendering.
 * @param value Finite scalar control; used when source is NULL. Dimensionless.
 * @param source Optional borrowed compatible control; NULL selects the scalar. Keep provider alive until replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves existing state.
 */
asig_status asig_trig_xnoise_midi_set_x2(asig_trig_xnoise_midi *self, double value, const asig_stream *source);

/**
 * @brief Select a shared RNG word without consuming it.
 * @param self Initialized processor; serialize RNG access.
 * @param state Borrowed initialized state word, or NULL for the owned fallback; owner must outlive connection.
 */
void asig_trig_xnoise_midi_set_random_state(asig_trig_xnoise_midi *self, uint32_t *state);

/**
 * @brief Select one of thirteen distributions, preserving generator history.
 * @param self Initialized processor.
 * @param type Distribution ID from zero through twelve, matching Xnoise numeric IDs.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves existing state.
 */
asig_status asig_trig_xnoise_midi_set_type(asig_trig_xnoise_midi *self, int type);

/**
 * @brief Reset distribution history and draw one initial loop-length word.
 * @param self Initialized processor with serialized access to its selected RNG.
 */
void asig_trig_xnoise_midi_reset_random(asig_trig_xnoise_midi *self);

/**
 * @brief Replace MIDI output mapping without drawing or resetting distribution history.
 * @param self Initialized processor; serialize with rendering.
 * @param scale Zero emits MIDI notes, one Hz, two transposition ratios relative to the integer range midpoint.
 * @param minimum First MIDI mapping endpoint; the sum/difference of endpoints must fit int.
 * @param maximum Second MIDI mapping endpoint; either order is accepted and mapped notes clip to [0,127].
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves mapping settings.
 */
asig_status asig_trig_xnoise_midi_set_mapping(asig_trig_xnoise_midi *self, int scale, int minimum, int maximum);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_TRIG_XNOISE_MIDI_H
