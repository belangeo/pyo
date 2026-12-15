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

/** @file change.h
 * @brief Change transition detection with native scheduling and arithmetic.
 */
#ifndef ASIG_CHANGE_H
#define ASIG_CHANGE_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Sends trigger that informs when input value has changed.
 *
 * Emit one when input is strictly outside last_value +/- 0.00001, using double bounds.
 * Only a triggering input updates last_value, allowing small changes to accumulate. The initial
 * last_value is zero. NaN comparisons are false and do not change history; repeated infinities do not trigger.
 * Initialize before use and keep storage stationary. Serialize processing, edits and destruction;
 * source owners outlive their connections. Stop/play and connection edits retain history.
 * Processing allocates nothing, invokes no host code and applies base output arithmetic after
 * detection. Native initialization leaves the stream inactive and unregistered.
 *
 * Change detector with owned output and a borrowed live audio input.
 */
typedef struct
{
    asig_object base; /**< Owned output, configuration, scheduling and arithmetic. */
    const asig_stream *input; /**< Borrowed readable stream of at least base.bufsize samples. */
    asig_sample last_value; /**< Last input that triggered, initially zero. */
} asig_change;

/**
 * @brief Allocate cleared output and initialize detector history.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive sample rate in Hz.
 * @param frames Positive block length in samples; allocation products must fit size_t.
 * @param input Borrowed readable input with at least frames samples; keep its owner alive while connected.
 * @param allocator Callbacks to copy, or NULL for defaults; context remains host-owned and outlives self.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failed edits preserve prior state.
 */
asig_status asig_change_init(
    asig_change *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registering the stream.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server whose effective rate/block length are copied; NULL fails.
 * @param input Borrowed readable input with at least the effective block length; retain its owner.
 * @param allocator Callbacks to copy, or NULL for defaults; context remains host-owned and outlives self.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failed edits preserve prior state.
 */
asig_status asig_change_init_from_server(
    asig_change *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Detect transitions for a complete block, then apply configured arithmetic.
 * @param self Initialized object with a live provider; serialize processing and all graph edits.
 */
void asig_change_process(asig_change *self);

/**
 * @brief Replace the input without resetting history or changing scheduling/arithmetic.
 * @param self Initialized object; serialize edits with processing.
 * @param input Borrowed readable stream with at least base.bufsize samples; retain its owner until disconnected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve prior state.
 */
asig_status asig_change_set_input(asig_change *self, const asig_stream *input);

/**
 * @brief Unregister, release output and clear storage without destroying the input provider.
 * @param self Initialized, zeroed or destroyed storage, or NULL; disconnect downstream consumers first.
 */
void asig_change_destroy(asig_change *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_CHANGE_H
