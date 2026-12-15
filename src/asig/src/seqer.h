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

/** @file seqer.h
 * @brief Polyphonic duration sequencer with prepared cycle-boundary updates.
 */
#ifndef ASIG_SEQER_H
#define ASIG_SEQER_H

#include "multi_output.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Generates a rhythmic sequence of trigger signals.
 *
 * Polyphonic duration sequencer with prepared cycle-boundary updates.
 *
 * A trigger is an audio signal with a value of 1 surrounded by 0s.
 *
 * The host starts the sequence; initialization does not start it.
 *
 * Keep initialized storage stable and serialize edits, processing and destruction. Borrowed source and RNG
 * owners outlive their connections. Processing allocates nothing and calls no host callbacks.
 * Initial scalar time and speed are one second and one respectively. Prepared sequence values are copied
 * in setters and committed only at cycle completion. Native reset restarts counters; stopping alone retains
 * progress. One-shot completion stops on the following callback. Invalid audio time/speed samples hold the
 * clock and emit no event. Raw pulse descriptors are channel-major and stay stable until destruction.
 */
typedef struct asig_seqer
{
    asig_multi_output base; /**< Owned configuration, scheduling and output storage. */
    void (*kernel)(struct asig_seqer *self); /**< Cached numerical kernel. */
    double time; /**< Scalar interval in seconds, initially 1. */
    const asig_stream *time_stream; /**< Optional borrowed audio-rate control. */
    double speed; /**< Scalar clock speed ratio, initially one. */
    const asig_stream *speed_stream; /**< Optional borrowed audio-rate control. */
    double sample_to_sec; /**< Fixed processing sample period in seconds. */
    double current_time; /**< Persistent elapsed clock in seconds. */
    double *seq; /**< Active sequence pointer into owned sequence_storage; do not free separately. */
    double when; /**< Latched next sequence interval in seconds. */
    asig_sample *buffer_streams; /**< Pulse-plane alias into owned base.samples; poly channel-major blocks. */
    int seqsize; /**< Active sequence length, at least one. */
    int poly; /**< Fixed positive round-robin voice count. */
    int tap; /**< Active sequence index. */
    int voice_count; /**< Next round-robin voice index. */
    int newseq; /**< Nonzero when a prepared sequence awaits a cycle boundary. */
    int onlyonce; /**< Nonzero requests one cycle followed by deferred stopping. */
    int to_stop; /**< Nonzero stops the producer at its next callback. */
    double *sequence_storage; /**< Owned active/pending sequence preparation storage. */
    double *pending_seq; /**< Prepared sequence committed at the next cycle boundary. */
    int pending_size; /**< Prepared sequence length. */
} asig_seqer;

/**
 * @brief Initialize inactive, unregistered native storage; configuration remains fixed.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocation products must fit size_t.
 * @param poly Positive voice count; poly * frames and all plane allocation products must fit int/size_t.
 * @param sequence Readable count-element array of finite nonnegative duration multipliers; copied on return.
 * @param count Sequence length from one through INT_MAX; allocation products must fit size_t.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_seqer_init(
    asig_seqer *self,
    double sample_rate,
    int frames,
    int poly,
    const double *sequence,
    size_t count,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registering outputs.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param server Initialized server; effective rate/block length are snapshotted and later changes do not reconfigure self.
 * @param poly Positive voice count; poly * frames and all plane allocation products must fit int/size_t.
 * @param sequence Readable count-element array of finite nonnegative duration multipliers; copied on return.
 * @param count Sequence length from one through INT_MAX; allocation products must fit size_t.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_seqer_init_from_server(
    asig_seqer *self,
    const asig_server *server,
    int poly,
    const double *sequence,
    size_t count,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation or host callbacks; component views do not advance the producer.
 * @param self Initialized object with live providers; serialize all access.
 */
void asig_seqer_process(asig_seqer *self);

/**
 * @brief Unregister and free owned storage; disconnect borrowed output consumers first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_seqer_destroy(asig_seqer *self);

/**
 * @brief Replace a scalar/audio control transactionally without resetting clock progress.
 * @param self Initialized object.
 * @param value Scalar interval in finite positive seconds; ignored when source is non-NULL.
 * @param source Borrowed block of at least base.bufsize samples, or NULL for scalar mode; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves control and dispatch.
 */
asig_status asig_seqer_set_time(asig_seqer *self, double value, const asig_stream *source);

/**
 * @brief Replace a scalar/audio control transactionally without resetting clock progress.
 * @param self Initialized object.
 * @param value Scalar finite speed ratio; ignored when source is non-NULL.
 * @param source Borrowed block of at least base.bufsize samples, or NULL for scalar mode; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves control and dispatch.
 */
asig_status asig_seqer_set_speed(asig_seqer *self, double value, const asig_stream *source);

/**
 * @brief Borrow a stable raw component block without processing or consuming events.
 * @param self Initialized producer, or NULL; keep alive until every consumer disconnects.
 * @param component Zero for pulses.
 * @param channel Voice index from zero through poly - 1.
 * @return Borrowed descriptor, or NULL for invalid object/component/channel; descriptors remain stable until destruction.
 */
const asig_stream * asig_seqer_get_output(const asig_seqer *self, int component, int channel);

/**
 * @brief Restart cycle counters and voice position; retain prepared controls and pending completion stop.
 * @param self Initialized producer.
 */
void asig_seqer_reset(asig_seqer *self);

/**
 * @brief Select cycle completion policy; completion defers stopping until the next producer callback.
 * @param self Initialized producer.
 * @param value Zero to loop, nonzero to request one complete cycle.
 */
void asig_seqer_set_onlyonce(asig_seqer *self, int value);

/**
 * @brief Prepare a cycle-boundary sequence replacement without allocation in rendering.
 * @param self Initialized sequencer.
 * @param sequence Readable count-element array of finite nonnegative multipliers, copied before return.
 * @param count Length from one through INT_MAX; allocation products must fit size_t.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure preserves initialized state.
 */
asig_status asig_seqer_set_seq(asig_seqer *self, const double *sequence, size_t count);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_SEQER_H
