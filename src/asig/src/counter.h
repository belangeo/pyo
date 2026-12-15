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

/** @file counter.h
 * @brief Native Counter processing and ownership.
 */
#ifndef ASIG_COUNTER_H
#define ASIG_COUNTER_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Integer count generator.
 *
 * Counter keeps track of all triggers received, outputs the current count constrained within `min` and
 * `max` range, and can be set to count up, down, or up-and-down.
 *
 * Owns Counter state; borrowed stream owners must outlive connections.
 */
typedef struct asig_counter
{
    asig_object base; /**< Owned scheduling, output and arithmetic. */
    const asig_stream *input_stream; /**< Borrowed trigger/source block; owner must outlive connection. */
    int64_t tmp; /**< Next signed counter value; reset through the native reset function. */
    int64_t min; /**< Configured counter lower/start bound. */
    int64_t max; /**< Exclusive upper counter bound. */
    int dir; /**< Counter/threshold direction mode, zero through two. */
    int direction; /**< Counter bounce increment, either one or minus one. */
    asig_sample value; /**< Held value or most recently selected target, in signal units. */
    void (*process)(struct asig_counter *self); /**< Cached scalar/audio generation kernel. */
} asig_counter;

/**
 * @brief Initialize an inactive, unregistered processor with default controls.
 * Defaults: bounds [0,100), increasing direction and zero held/next values.
 * Connect required input streams and configure required lists before processing. Serialize access with rendering.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive rate in Hz, snapshotted for processing and scheduling.
 * @param frames Positive fixed processing block length in samples.
 * @param allocator Copied callbacks or NULL for default; may point inside self. Context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_counter_init(asig_counter *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Initialize from the effective server rate/block snapshot without registering the stream.
 * @param self Uninitialized or destroyed storage; failed initialization is safe to destroy.
 * @param server Initialized server whose effective configuration is copied; no ownership is taken.
 * @param allocator Copied callbacks or NULL for default; context must outlive self and may point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_counter_init_from_server(
    asig_counter *self,
    const asig_server *server,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release owned buffers; borrowed providers remain unchanged.
 * @param self Initialized, zero-initialized or destroyed object; NULL is accepted.
 */
void asig_counter_destroy(asig_counter *self);

/**
 * @brief Render one complete block and apply current output arithmetic.
 * Events are exact samples equal to one. Rendering allocates no storage. No host callback is invoked.
 * @param self Initialized object with live compatible connections; serialize edits with processing.
 */
void asig_counter_process(asig_counter *self);

/**
 * @brief Replace the input connection or scalar control without resetting history.
 * @param self Initialized processor; serialize edits with rendering.
 * @param value Ignored for a required source connection.
 * @param source Required borrowed stream with at least base.bufsize samples.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves existing state.
 */
asig_status asig_counter_set_input(asig_counter *self, double value, const asig_stream *source);

/**
 * @brief Replace counter bounds/direction without resetting progress or held output.
 * @param self Initialized processor; serialize configuration with rendering.
 * @param minimum Signed inclusive lower bound.
 * @param maximum Signed exclusive upper bound; degenerate/reversed bounds retain counter wrap rules.
 * @param direction Zero increments, one decrements, two alternates direction at bounds.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves settings.
 */
asig_status asig_counter_configure(asig_counter *self, int64_t minimum, int64_t maximum, int direction);

/**
 * @brief Reset the next counter value, leaving held output and bounce direction unchanged.
 * @param self Initialized processor; serialize access with rendering.
 * @param value Explicit signed count, ignored when use_default is nonzero.
 * @param use_default Nonzero chooses minimum, or maximum-1 in decreasing mode, with saturation at signed limits.
 */
void asig_counter_reset(asig_counter *self, int64_t value, int use_default);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_COUNTER_H
