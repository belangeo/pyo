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

/** @file rms.h
 * @brief Block root mean square amplitude processor.
 */

#ifndef ASIG_RMS_H
#define ASIG_RMS_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Returns the RMS (Root-Mean-Square) value of a signal.
 *
 * The output signal holds the RMS amplitude of the input signal. A new RMS value is computed every
 * processing block, making the output useful for meter drawing. The host can read the measured value to
 * update a display.
 *
 * Outputs the previous block RMS; get_value returns the newly measured raw RMS. Initialized objects must stay at stable addresses. Serialize access;
 * keep input and arithmetic sources alive until disconnected or destruction.
 * Configure arithmetic and scheduling through the public base object API.
 *
 * Block root mean square amplitude with owned output and a borrowed input stream.
 */
typedef struct
{
    asig_object base; /**< Owned output, arithmetic and scheduling state. */
    const asig_stream *input; /**< Borrowed input providing base.bufsize samples. */
    asig_sample follow; /**< Most recently measured raw block RMS. */
} asig_rms;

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
asig_status asig_rms_init(
    asig_rms *self,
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
asig_status asig_rms_init_from_server(
    asig_rms *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Unregister the stream, free output and clear state; repeated calls are safe.
 * @param[in,out] self Initialized, zeroed or failed state, or NULL. Disconnect consumers first.
 */
void asig_rms_destroy(asig_rms *self);

/**
 * @brief Replace the borrowed input without resetting analysis history.
 * @param[in,out] self Initialized processor.
 * @param[in] input Stream providing base.bufsize samples; keep it alive until replaced.
 * Input must not overlap the owned output buffer.
 * @retval ASIG_OK Input replaced.
 * @retval ASIG_INVALID_ARGUMENT Invalid, short or aliased stream; previous input preserved.
 */
asig_status asig_rms_set_input(asig_rms *self, const asig_stream *input);

/**
 * @brief Analyze one complete block and apply base output arithmetic, without allocating.
 * @param[in,out] self Initialized processor with valid borrowed sources. Runs even when inactive.
 */
void asig_rms_process(asig_rms *self);

/**
 * @brief Access the owned scheduling stream.
 * @param[in,out] self Initialized processor.
 * @return Borrowed stream valid until destruction; register it for server-driven processing.
 */
asig_stream *asig_rms_get_stream(asig_rms *self);

/**
 * @brief Access the latest arithmetic-processed output block.
 * @param[in,out] self Initialized processor.
 * @return Borrowed array of base.bufsize samples, valid until destruction or next processing call.
 */
asig_sample *asig_rms_get_data(asig_rms *self);

/**
 * @brief Read the latest measured amplitude before output arithmetic.
 * @param[in] self Initialized processor.
 * @return Raw amplitude of the most recently processed block, initially zero.
 */
asig_sample asig_rms_get_value(const asig_rms *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_RMS_H
