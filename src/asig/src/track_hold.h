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

/** @file track_hold.h
 * @brief Native TrackHold processing.
 */
#ifndef ASIG_TRACK_HOLD_H
#define ASIG_TRACK_HOLD_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Performs a track-and-hold operation on its input.
 *
 * TrackHold lets pass the signal in `input` without modification but hold a sample according to the
 * value of `controlsig`. If `controlsig` equals `value`, the input is sampled and held, otherwise, it
 * passes thru.
 *
 * The control input is required. Follow outside the strict target +/-0.0001 interval; capture on entry and hold
 * within it. Target and initial held output default to zero.
 * Initialize before use, retain connected providers, and serialize edits with rendering.
 *
 * Owns TrackHold processing state and buffers.
 */
typedef struct asig_track_hold
{
    asig_object base; /**< Owned scheduling, arithmetic and output storage. */
    const asig_stream *input_stream; /**< Borrowed input; provider must outlive its connection. */
    asig_sample current_value; /**< Held input sample, initially zero. */
    int flag; /**< Capture arm state; setters preserve this gate history. */
    const asig_stream *control_stream; /**< Borrowed compatible secondary input. */
    double value; /**< Scalar control before sample conversion. */
    const asig_stream *value_stream; /**< Optional borrowed audio control. */
    void (*process)(struct asig_track_hold *self); /**< Cached numerical kernel. */
} asig_track_hold;

/**
 * @brief Initialize an inactive, unregistered utility processor.
 * Connect required providers before processing. Hosts serialize rendering and edits.
 * @param self Uninitialized or destroyed object; failure is safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive output processing rate in Hz.
 * @param frames Positive fixed output block length in samples.
 * @param allocator Copied allocator or NULL for default; may point inside self. Keep context alive until
 * destruction.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_track_hold_init(
    asig_track_hold *self,
    double sample_rate,
    int frames,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registering the stream.
 * @param self Uninitialized or destroyed object; failed initialization is safe to destroy.
 * @param server Initialized borrowed server; effective rate/block length are copied.
 * @param allocator Copied callbacks or NULL for default; context remains host-owned and must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_track_hold_init_from_server(
    asig_track_hold *self,
    const asig_server *server,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release owned buffers, leaving borrowed providers untouched.
 * @param self Initialized, zero-initialized or destroyed object; NULL is accepted.
 */
void asig_track_hold_destroy(asig_track_hold *self);

/**
 * @brief Process the configured output block without allocating.
 * Uses cached numerical and output-arithmetic dispatch; no host callbacks are invoked.
 * @param self Initialized processor with live compatible providers; serialize access with edits.
 */
void asig_track_hold_process(asig_track_hold *self);

/**
 * @brief Replace the input control or connection without resetting history.
 * @param self Initialized processor with serialized access.
 * @param value Ignored for a required stream.
 * @param source Required borrowed stream of at least base.bufsize samples; retain its provider until replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current configuration.
 */
asig_status asig_track_hold_set_input(asig_track_hold *self, double value, const asig_stream *source);

/**
 * @brief Replace the control control or connection without resetting history.
 * @param self Initialized processor with serialized access.
 * @param value Ignored for a required stream.
 * @param source Required borrowed stream of at least base.bufsize samples; retain its provider until replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current configuration.
 */
asig_status asig_track_hold_set_control(asig_track_hold *self, double value, const asig_stream *source);

/**
 * @brief Replace the value control or connection without resetting history.
 * @param self Initialized processor with serialized access.
 * @param value Scalar signal/control value, selected when source is NULL; nonfinite values follow numerical sample
 * rules.
 * @param source Optional borrowed stream of at least base.bufsize samples; retain its provider until replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current configuration.
 */
asig_status asig_track_hold_set_value(asig_track_hold *self, double value, const asig_stream *source);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_TRACK_HOLD_H
