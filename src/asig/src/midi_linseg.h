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

/** @file midi_linseg.h
 * @brief Gate-driven held linear breakpoint envelope and completion output.
 */
#ifndef ASIG_MIDI_LINSEG_H
#define ASIG_MIDI_LINSEG_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Line segments trigger.
 *
 * Gate-driven held linear breakpoint envelope and completion output.
 *
 * MidiLinseg starts reading a break-points line segments each time it receives a positive value in its
 * `input` parameter.
 *
 * Keep initialized storage stable and serialize edits, processing and destruction. Borrowed input, provider and callback
 * owners outlive their connections. Processing allocates nothing and calls no host callbacks.
 * Positive gates start/retrigger after release, zero releases the held point, and negatives retain
 * gate state. Point arrays are copied; set_points prepares the next note-on snapshot without allocation
 * in rendering. Repeated/decreasing times retain single-boundary-per-sample transitions. The held index
 * normalizes to the midpoint when outside [1,point_count). Current levels persist for restart continuity.
 * Raw completion is independent of arithmetic; stopping clears ordinary output and retains internal state.
 */
typedef struct asig_midi_linseg
{
    asig_object base; /**< Owned scheduling, fixed configuration and output storage. */
    double current_time; /**< Elapsed envelope clock in double-precision seconds. */
    double current_value; /**< Persistent double-precision envelope level. */
    asig_sample sample_to_sec; /**< Sample-precision seconds per sample. */
    double increment; /**< Latched double-precision per-sample value increment. */
    asig_sample *targets; /**< Active point values borrowed from owned storage; do not free separately. */
    asig_sample *times; /**< Active point times in seconds borrowed from storage. */
    asig_sample amp_scaling; /**< Positive gate amplitude latched at note-on. */
    int which; /**< Next point-boundary index. */
    int flag; /**< Nonzero advances the envelope. */
    int note_on; /**< Nonzero while a positive gate is held. */
    int hold; /**< Active held point index, normalized on note-on. */
    int pending_hold; /**< Requested held index, latched at the next note-on. */
    int waiting; /**< Nonzero holds the clock at the sustain point. */
    int new_list; /**< Nonzero until a prepared point replacement is adopted. */
    int point_count; /**< Positive active point count. */
    int start_from_last; /**< Nonzero starts the next segment from the retained current level. */
    asig_sample *trigs_buffer; /**< Owned raw completion block; independent of output arithmetic. */
    const asig_stream *input_stream; /**< Borrowed gate/velocity input; provider outlives connection. */
    asig_sample *storage; /**< Owned active times followed by targets. */
    asig_sample *pending_storage; /**< Owned pending/retired point storage. */
    int pending_count; /**< Prepared replacement count. */
    asig_stream trigger_stream; /**< Stable raw completion descriptor; consumers borrow it. */
} asig_midi_linseg;

/**
 * @brief Initialize inactive, unregistered storage with configured initial held values.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocation products must fit size_t.
 * @param input Borrowed stream with at least frames samples; owner outlives connection.
 * @param times Readable count-element times in seconds, copied before return.
 * @param targets Readable count-element finite targets, copied before return.
 * @param count Positive point count; sample allocation products must fit size_t.
 * @param hold Requested held breakpoint index, normalized on the next note-on.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_midi_linseg_init(
    asig_midi_linseg *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_sample *times,
    const asig_sample *targets,
    int count,
    int hold,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective native server configuration; later changes do not reconfigure self.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; effective configuration is snapshotted without registration.
 * @param input Borrowed stream with at least frames samples; owner outlives connection.
 * @param times Readable count-element times in seconds, copied before return.
 * @param targets Readable count-element finite targets, copied before return.
 * @param count Positive point count; sample allocation products must fit size_t.
 * @param hold Requested held breakpoint index, normalized on the next note-on.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_midi_linseg_init_from_server(
    asig_midi_linseg *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_sample *times,
    const asig_sample *targets,
    int count,
    int hold,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation; only explicitly configured native callbacks are invoked.
 * @param self Initialized object with live providers; host serializes all access.
 */
void asig_midi_linseg_process(asig_midi_linseg *self);

/**
 * @brief Unregister and free owned storage; disconnect consumers first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_midi_linseg_destroy(asig_midi_linseg *self);

/**
 * @brief Prepare a point replacement for adoption on the next note-on; failure preserves the previous pending list.
 * @param self Initialized envelope.
 * @param times Readable count-element finite times, in seconds; copied before return.
 * @param targets Readable count-element finite values; copied before return.
 * @param count Positive count; allocation products must fit size_t.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure preserves initialized state.
 */
asig_status asig_midi_linseg_set_points(
    asig_midi_linseg *self,
    const asig_sample *times,
    const asig_sample *targets,
    int count
);

/**
 * @brief Validate and replace a scalar setting without changing scheduling.
 * @param self Initialized object.
 * @param value Requested held index, latched at the next note-on.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the previous setting unchanged.
 */
asig_status asig_midi_linseg_set_hold(asig_midi_linseg *self, int value);

/**
 * @brief Replace the gate input without resetting envelope progress.
 * @param self Initialized envelope.
 * @param input Borrowed readable gate stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_midi_linseg_set_input(asig_midi_linseg *self, const asig_stream *input);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_MIDI_LINSEG_H
