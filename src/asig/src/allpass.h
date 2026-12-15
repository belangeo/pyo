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

/** @file allpass.h
 * @brief Allpass native filtering and persistent history.
 */
#ifndef ASIG_ALLPASS_H
#define ASIG_ALLPASS_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Delay line based allpass filter.
 *
 * Allpass is based on the combination of feedforward and feedback comb filter. This kind of filter is
 * often used in simple digital reverb implementations.
 *
 * Initialize before use, keep storage at a stable address, and serialize all access.
 * Invalid audio delay indices emit raw zero and hold ring state for that sample.
 * Borrowed source owners must remain alive until disconnected. Use base for scheduling and arithmetic.
 *
 * Owned Allpass state with borrowed sources and cached dispatch.
 */
typedef struct asig_allpass
{
    asig_object base; /**< Owned output, arithmetic, stream and fixed configuration. */
    void (*process)(struct asig_allpass *self); /**< Cached processing kernel. */
    const asig_stream *input; /**< Borrowed readable audio source; owner outlives connection. */
    double delay; /**< Delay in seconds; scalar default 0. */
    const asig_stream *delay_stream; /**< Optional borrowed control source. */
    double feedback; /**< Feedback coefficient; scalar default 0. */
    const asig_stream *feedback_stream; /**< Optional borrowed control source. */
    asig_sample max_delay; /**< Persistent filter state. */
    long size; /**< Persistent filter state. */
    int in_count; /**< Persistent filter state. */
    asig_sample *buffer; /**< Owned workspace. */
    asig_sample *storage; /**< Owned contiguous workspace allocation. */
} asig_allpass;

/**
 * @brief Initialize an inactive, unregistered Allpass with zero history and unit output arithmetic.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive rate in Hz.
 * @param frames Positive block size in samples.
 * @param input Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param max_delay Finite positive maximum delay in seconds; rounded ring length must fit int and allocation limits.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_allpass_init(
    asig_allpass *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    asig_sample max_delay,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registering a stream.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param server Initialized server; later configuration changes do not reconfigure this object.
 * @param input Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param max_delay Finite positive maximum delay in seconds; rounded ring length must fit int and allocation limits.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_allpass_init_from_server(
    asig_allpass *self,
    const asig_server *server,
    const asig_stream *input,
    asig_sample max_delay,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and free owned storage; disconnect consumers first.
 * @param self Initialized, zeroed, or destroyed storage; NULL is accepted.
 */
void asig_allpass_destroy(asig_allpass *self);

/**
 * @brief Process one block and apply cached output arithmetic without allocation.
 * @param self Initialized processor with live borrowed sources; serialize processing and edits.
 */
void asig_allpass_process(asig_allpass *self);

/**
 * @brief Replace the borrowed input connection without resetting history.
 * @param self Initialized processor.
 * @param input Readable stream of at least base.bufsize samples; owner must outlive the connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_allpass_set_input(asig_allpass *self, const asig_stream *input);

/**
 * @brief Set a scalar or borrowed audio control without resetting history.
 * @param self Initialized processor.
 * @param value Delay in seconds. Used when source is NULL; processing retains the filter equations and clamps. NaN scalar values are rejected.
 * @param source Optional readable stream of at least base.bufsize samples; owner outlives the connection. Audio values are read for every sample.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_allpass_set_delay(asig_allpass *self, double value, const asig_stream *source);

/**
 * @brief Set a scalar or borrowed audio control without resetting history.
 * @param self Initialized processor.
 * @param value Feedback coefficient. Used when source is NULL; processing retains the filter equations and clamps.
 * @param source Optional readable stream of at least base.bufsize samples; owner outlives the connection. Audio values are read for every sample.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_allpass_set_feedback(asig_allpass *self, double value, const asig_stream *source);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_ALLPASS_H
