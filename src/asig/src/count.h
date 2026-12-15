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

/** @file count.h
 * @brief Native Count processing and ownership.
 */
#ifndef ASIG_COUNT_H
#define ASIG_COUNT_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Counts integers at audio rate.
 *
 * Count generates a signal increasing by 1 each sample when it receives a trigger. It can be used to do
 * sample playback using TableIndex.
 *
 * Owns Count state; borrowed stream owners must outlive connections.
 */
typedef struct asig_count
{
    asig_object base; /**< Owned scheduling, output and arithmetic. */
    const asig_stream *input_stream; /**< Borrowed trigger/source block; owner must outlive connection. */
    uint64_t count; /**< Unsigned 64-bit elapsed/counting samples; Timer saturates and Count wraps. */
    uint64_t min; /**< Configured counter lower/start bound. */
    uint64_t max; /**< Inclusive last count; zero disables bound-based wrapping. */
    int started; /**< Nonzero after a start trigger until the timer stops; Count remains started. */
    void (*process)(struct asig_count *self); /**< Cached scalar/audio generation kernel. */
} asig_count;

/**
 * @brief Initialize an inactive, unregistered processor with default controls.
 * Defaults: minimum/maximum zero and stopped. Unit inputs restart counting at minimum; an unstarted processor outputs minimum.
 * Connect required input streams and configure required lists before processing. Serialize access with rendering.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive rate in Hz, snapshotted for processing and scheduling.
 * @param frames Positive fixed processing block length in samples.
 * @param allocator Copied callbacks or NULL for default; may point inside self. Context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_count_init(asig_count *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Initialize from the effective server rate/block snapshot without registering the stream.
 * @param self Uninitialized or destroyed storage; failed initialization is safe to destroy.
 * @param server Initialized server whose effective configuration is copied; no ownership is taken.
 * @param allocator Copied callbacks or NULL for default; context must outlive self and may point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_count_init_from_server(asig_count *self, const asig_server *server, const asig_allocator *allocator);

/**
 * @brief Unregister and release owned buffers; borrowed providers remain unchanged.
 * @param self Initialized, zero-initialized or destroyed object; NULL is accepted.
 */
void asig_count_destroy(asig_count *self);

/**
 * @brief Render one complete block and apply current output arithmetic.
 * Events are exact samples equal to one. Rendering allocates no storage. No host callback is invoked.
 * @param self Initialized object with live compatible connections; serialize edits with processing.
 */
void asig_count_process(asig_count *self);

/**
 * @brief Replace the input connection or scalar control without resetting history.
 * @param self Initialized processor; serialize edits with rendering.
 * @param value Ignored for a required source connection.
 * @param source Required borrowed stream with at least base.bufsize samples.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves existing state.
 */
asig_status asig_count_set_input(asig_count *self, double value, const asig_stream *source);

/**
 * @brief Replace continuous-count bounds without restarting the current counter.
 * @param self Initialized processor; serialize access with rendering.
 * @param minimum Inclusive starting count selected on each unit trigger.
 * @param maximum Inclusive last count before wrapping to minimum; zero disables bound-based wrapping.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT for NULL self.
 * Unsigned 64-bit overflow wraps independently of maximum.
 */
asig_status asig_count_set_bounds(asig_count *self, uint64_t minimum, uint64_t maximum);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_COUNT_H
