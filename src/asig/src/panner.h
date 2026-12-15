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

/** @file panner.h
 * @brief Panner multichannel gain producer.
 */
#ifndef ASIG_PANNER_H
#define ASIG_PANNER_H

#include "multi_output.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Cosine panner with control on the spread factor.
 *
 * Panner producer. No allocation or host callbacks occur during processing; stopped blocks persist.
 */
typedef struct asig_panner
{
    asig_multi_output base; /**< Owned planar output blocks and scheduling. */
    const asig_stream *input; /**< Borrowed audio provider. */
    int chnls; /**< Fixed positive channel count. */
    int k1; /**< Previous first channel sample offset. */
    int k2; /**< Previous second channel sample offset. */
    void (*process)(struct asig_panner *self); /**< Cached scalar/audio dispatch. */
    double pan; /**< Scalar control before sample conversion. */
    const asig_stream *pan_source; /**< Borrowed optional audio control. */
    double spread; /**< Scalar control before sample conversion. */
    const asig_stream *spread_source; /**< Borrowed optional audio control. */
} asig_panner;

/**
 * @brief Initialize an inactive planar producer; no stream is registered.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive sample rate in Hz.
 * @param frames Positive block length in samples.
 * @param input Borrowed readable stream with at least frames samples; keep its owner alive while connected.
 * @param outputs Positive output count; channel/block products must fit int and size_t.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve existing state.
 */
asig_status asig_panner_init(
    asig_panner * self,
    double sample_rate,
    int frames,
    const asig_stream * input,
    int outputs,
    const asig_allocator * allocator
);

/**
 * @brief Initialize using the current effective server configuration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param server Initialized server whose effective rate and block size are copied.
 * @param input Borrowed readable stream with at least frames samples; keep its owner alive while connected.
 * @param outputs Positive fixed output count.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve existing state.
 */
asig_status asig_panner_init_from_server(
    asig_panner * self,
    const asig_server * server,
    const asig_stream * input,
    int outputs,
    const asig_allocator * allocator
);

/**
 * @brief Update all component blocks once without allocating.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 */
void asig_panner_process(asig_panner * self);

/**
 * @brief Replace the borrowed audio input without resetting controls or output history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param input Borrowed readable stream with at least frames samples; keep its owner alive while connected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_panner_set_input(asig_panner * self, const asig_stream * input);

/**
 * @brief Set a scalar or sample-rate control and select cached dispatch.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param value Normalized pan in [0,1], clipped before use; ignored when source is non-NULL. Nonfinite values use zero.
 * @param source Optional borrowed audio control in the same units, with a compatible block length; takes priority over value.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_panner_set_pan(asig_panner * self, double value, const asig_stream * source);

/**
 * @brief Set a scalar or sample-rate control and select cached dispatch.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param value Normalized spread in [0,1], clipped before use; ignored for mono/stereo. Nonfinite values use zero.
 * @param source Optional borrowed audio control in the same units, with a compatible block length; takes priority over value.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_panner_set_spread(asig_panner * self, double value, const asig_stream * source);

/**
 * @brief Unregister and release owned storage; disconnect consumers first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_panner_destroy(asig_panner * self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_PANNER_H
