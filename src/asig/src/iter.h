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

/** @file iter.h
 * @brief Native Iter processing and ownership.
 */
#ifndef ASIG_ITER_H
#define ASIG_ITER_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Selects a scalar value or an audio signal for trigger-driven iteration.
 *
 * One scalar or borrowed compatible audio choice.
 */
typedef struct
{
    double value; /**< Scalar value when stream is NULL. */
    const asig_stream *stream; /**< Borrowed stream of at least the processor block length. */
} asig_iter_value;

/**
 * @brief Triggers iterate over a list of values.
 *
 * Iter loops over a list of user-defined values. When a trigger is received in `input`, Iter moves up to
 * the next value in the list, with wrap-around.
 *
 * Owns Iter state; borrowed stream owners must outlive connections.
 */
typedef struct asig_iter
{
    asig_object base; /**< Owned scheduling, output and arithmetic. */
    const asig_stream *input_stream; /**< Borrowed trigger/source block; owner must outlive connection. */
    int choice_count; /**< Number of entries in the owned choice array. */
    int choice_index; /**< Index selected on the next trigger, wrapping at choice_count. */
    asig_sample value; /**< Held value or most recently selected target, in signal units. */
    asig_stream completion; /**< Stable nonscheduled zero/one output; borrowed until owner destruction. */
    asig_sample *trigs_buffer; /**< Owned raw completion block, unaffected by ordinary output arithmetic. */
    asig_iter_value *choices; /**< Owned typed scalar/audio selection array. */
    const asig_stream *audio_value; /**< Currently held audio source, borrowed until the next selection. */
    void (*process)(struct asig_iter *self); /**< Cached scalar/audio generation kernel. */
} asig_iter;

/**
 * @brief Initialize an inactive, unregistered processor with default controls.
 * Defaults: no choices, next index zero and held scalar zero. Configure a nonempty list before processing.
 * Connect required input streams and configure required lists before processing. Serialize access with rendering.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive rate in Hz, snapshotted for processing and scheduling.
 * @param frames Positive fixed processing block length in samples.
 * @param allocator Copied callbacks or NULL for default; may point inside self. Context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_iter_init(asig_iter *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Initialize from the effective server rate/block snapshot without registering the stream.
 * @param self Uninitialized or destroyed storage; failed initialization is safe to destroy.
 * @param server Initialized server whose effective configuration is copied; no ownership is taken.
 * @param allocator Copied callbacks or NULL for default; context must outlive self and may point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_iter_init_from_server(asig_iter *self, const asig_server *server, const asig_allocator *allocator);

/**
 * @brief Unregister and release owned buffers; borrowed providers remain unchanged.
 * @param self Initialized, zero-initialized or destroyed object; NULL is accepted.
 */
void asig_iter_destroy(asig_iter *self);

/**
 * @brief Render one complete block and apply current output arithmetic.
 * Events are exact samples equal to one. Rendering allocates no storage. No host callback is invoked.
 * @param self Initialized object with live compatible connections; serialize edits with processing.
 */
void asig_iter_process(asig_iter *self);

/**
 * @brief Replace the input connection or scalar control without resetting history.
 * @param self Initialized processor; serialize edits with rendering.
 * @param value Ignored for a required source connection.
 * @param source Required borrowed stream with at least base.bufsize samples.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves existing state.
 */
asig_status asig_iter_set_input(asig_iter *self, double value, const asig_stream *source);

/**
 * @brief Atomically copy typed choices, retaining the currently held audio connection.
 * @param self Initialized processor.
 * @param values Borrowed count descriptors. Stream providers remain borrowed, including the selected previous stream until replaced by a trigger.
 * @param count Positive count no greater than INT_MAX.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure preserves choices.
 */
asig_status asig_iter_set_choice(asig_iter *self, const asig_iter_value *values, size_t count);

/**
 * @brief Select the next choice index without changing the currently held value or audio source.
 * @param self Initialized processor with a configured choice array; serialize with rendering.
 * @param index Zero-based index; negative or out-of-range values select zero.
 */
void asig_iter_reset(asig_iter *self, int64_t index);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_ITER_H
