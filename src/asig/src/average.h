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

/** @file average.h
 * @brief Average native filtering and persistent history.
 */
#ifndef ASIG_AVERAGE_H
#define ASIG_AVERAGE_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Moving average filter.
 *
 * As the name implies, the moving average filter operates by averaging a number of points from the input
 * signal to produce each point in the output signal. In spite of its simplicity, the moving average
 * filter is optimal for a common task: reducing random noise while retaining a sharp step response.
 *
 * A double accumulator tracks the window sum. Startup emits zeros before the half-window point; size
 * replacement clears the ring and restarts startup.
 * Initialize before use, keep storage at a stable address, and serialize all access.
 * Borrowed source owners must remain alive until disconnected. Use base for scheduling and arithmetic.
 *
 * Owned Average state with borrowed sources and cached dispatch.
 */
typedef struct asig_average
{
    asig_object base; /**< Owned output, arithmetic, stream and fixed configuration. */
    void (*process)(struct asig_average *self); /**< Cached processing kernel. */
    const asig_stream *input; /**< Borrowed readable audio source; owner outlives connection. */
    int size; /**< Persistent filter state. */
    int half_size; /**< Persistent filter state. */
    int in_count; /**< Persistent filter state. */
    int init; /**< Persistent filter state. */
    double current_value; /**< Persistent filter state. */
    double one_on_size; /**< Persistent filter state. */
    asig_sample *buffer; /**< Owned workspace. */
    asig_sample *storage; /**< Owned contiguous workspace allocation. */
} asig_average;

/**
 * @brief Initialize an inactive, unregistered Average with zero history and unit output arithmetic.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive rate in Hz.
 * @param frames Positive block size in samples.
 * @param input Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param size Positive moving-average length in samples.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_average_init(
    asig_average *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int size,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registering a stream.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param server Initialized server; later configuration changes do not reconfigure this object.
 * @param input Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param size Positive moving-average length in samples.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_average_init_from_server(
    asig_average *self,
    const asig_server *server,
    const asig_stream *input,
    int size,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and free owned storage; disconnect consumers first.
 * @param self Initialized, zeroed, or destroyed storage; NULL is accepted.
 */
void asig_average_destroy(asig_average *self);

/**
 * @brief Process one block and apply cached output arithmetic without allocation.
 * @param self Initialized processor with live borrowed sources; serialize processing and edits.
 */
void asig_average_process(asig_average *self);

/**
 * @brief Replace the borrowed input connection without resetting history.
 * @param self Initialized processor.
 * @param input Readable stream of at least base.bufsize samples; owner must outlive the connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_average_set_input(asig_average *self, const asig_stream *input);

/**
 * @brief Replace workspace atomically and reset history using the current controls.
 * @param self Initialized processor.
 * @param size Positive size; checked allocation products and indices must fit native limits.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure preserves all state.
 */
asig_status asig_average_set_size(asig_average *self, int size);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_AVERAGE_H
