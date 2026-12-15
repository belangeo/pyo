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

/** @file z_cross.h
 * @brief Zero-crossing density processor.
 */

#ifndef ASIG_Z_CROSS_H
#define ASIG_Z_CROSS_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Zero-crossing counter.
 *
 * Output signal is the number of zero-crossing that occurred during each buffer size, normalized between
 * 0 and 1.
 *
 * Reports the previous block crossing count divided by block length. Initialized objects must stay at stable addresses. Serialize access;
 * keep input and arithmetic sources alive until disconnected or destruction.
 * Configure arithmetic and scheduling through the public base object API.
 *
 * Zero-crossing density with owned output and a borrowed input stream.
 */
typedef struct
{
    asig_object base; /**< Owned output, arithmetic and scheduling state. */
    const asig_stream *input; /**< Borrowed input providing base.bufsize samples. */
    asig_sample thresh; /**< Minimum absolute difference across a crossing. */
    asig_sample last_value; /**< Previous block crossing density. */
    asig_sample last_sample; /**< Final input sample of the previous block. */
} asig_z_cross;

/**
 * @brief Initialize inactive, unregistered analysis state with zero history.
 * @param[out] self Uninitialized or destroyed storage; do not reinitialize a live object.
 * @param[in] sample_rate Finite positive sample rate in Hz.
 * @param[in] frames Positive block length in samples.
 * @param[in] input Borrowed stream with at least frames valid samples; keep alive during use.
 * @param[in] allocator Allocator to copy, or NULL for defaults; its context must outlive self.
 * @retval ASIG_OK Initialized; multiplication defaults to 1 and addition to 0.
 * @retval ASIG_INVALID_ARGUMENT Invalid configuration, input or allocator; safe to destroy.
 * @retval ASIG_OUT_OF_MEMORY Output allocation failed; safe to destroy.
 */
asig_status asig_z_cross_init(
    asig_z_cross *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Initialize using a snapshot of a server's effective configuration.
 * @param[out] self Uninitialized or destroyed storage; same ownership/defaults as init.
 * @param[in] server Initialized server; later resampling changes do not reconfigure self.
 * @param[in] input Borrowed stream with at least the effective block length in samples.
 * @param[in] allocator Allocator to copy, or NULL; context must outlive self.
 * @return ASIG_OK on success, ASIG_INVALID_ARGUMENT for invalid arguments, or
 * ASIG_OUT_OF_MEMORY on allocation failure; failed initialization is safe to destroy.
 */
asig_status asig_z_cross_init_from_server(
    asig_z_cross *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Unregister the stream, free output and clear state; repeated calls are safe.
 * @param[in,out] self Initialized, zeroed or failed state, or NULL. Disconnect consumers first.
 */
void asig_z_cross_destroy(asig_z_cross *self);

/**
 * @brief Replace the borrowed input without resetting analysis history.
 * @param[in,out] self Initialized processor.
 * @param[in] input Stream providing base.bufsize samples; keep it alive until replaced.
 * Input must not overlap the owned output buffer.
 * @retval ASIG_OK Input replaced.
 * @retval ASIG_INVALID_ARGUMENT Invalid, short or aliased stream; previous input preserved.
 */
asig_status asig_z_cross_set_input(asig_z_cross *self, const asig_stream *input);

/**
 * @brief Analyze one complete block and apply base output arithmetic, without allocating.
 * @param[in,out] self Initialized processor with valid borrowed sources. Runs even when inactive.
 */
void asig_z_cross_process(asig_z_cross *self);

/**
 * @brief Access the owned scheduling stream.
 * @param[in,out] self Initialized processor.
 * @return Borrowed stream valid until destruction; register it for server-driven processing.
 */
asig_stream *asig_z_cross_get_stream(asig_z_cross *self);

/**
 * @brief Access the latest arithmetic-processed output block.
 * @param[in,out] self Initialized processor.
 * @return Borrowed array of base.bufsize samples, valid until destruction or next processing call.
 */
asig_sample *asig_z_cross_get_data(asig_z_cross *self);

/**
 * @brief Set the minimum sample difference required to count a sign crossing.
 * @param[in,out] self Initialized processor.
 * @param[in] value Finite threshold in sample amplitude units, narrowed to sample precision.
 * Negative thresholds allow every sign crossing. History is preserved.
 */
void asig_z_cross_set_thresh(asig_z_cross *self, double value);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_Z_CROSS_H
