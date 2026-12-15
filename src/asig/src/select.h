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

/** @file select.h
 * @brief Select transition detection with native scheduling and arithmetic.
 */
#ifndef ASIG_SELECT_H
#define ASIG_SELECT_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Sends trigger on matching integer values.
 *
 * Select takes in input an audio signal containing integer numbers and sends a trigger when the input
 * matches `value` parameter. This object is especially designed to be used with Counter object.
 *
 * Emit one when the input exactly matches value and differs from the preceding sample.
 * The signed integer target converts to sample precision during comparison, so very large targets
 * can match rounded sample values. Every input, including NaN, becomes the preceding sample.
 * The initial preceding sample is -99, so an initial -99 target/input does not emit a pulse.
 * Initialize before use and keep storage stationary. Serialize processing, edits and destruction;
 * source owners outlive their connections. Stop/play and connection/target edits retain history.
 * Processing allocates nothing, invokes no host code and applies base output arithmetic after
 * detection. Native initialization leaves the stream inactive and unregistered.
 *
 * Select detector with owned output and a borrowed live audio input.
 */
typedef struct
{
    asig_object base; /**< Owned output, configuration, scheduling and arithmetic. */
    const asig_stream *input; /**< Borrowed readable stream of at least base.bufsize samples. */
    int64_t value; /**< Signed integer comparison target, converted to sample precision during comparison. */
    asig_sample last_value; /**< Previous input sample. */
} asig_select;

/**
 * @brief Allocate cleared output and initialize detector history.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive sample rate in Hz.
 * @param frames Positive block length in samples; allocation products must fit size_t.
 * @param input Borrowed readable input with at least frames samples; keep its owner alive while connected.
 * @param value Signed 64-bit target; matching follows sample-precision integer conversion.
 * @param allocator Callbacks to copy, or NULL for defaults; context remains host-owned and outlives self.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failed edits preserve prior state.
 */
asig_status asig_select_init(
    asig_select *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int64_t value,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registering the stream.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server whose effective rate/block length are copied; NULL fails.
 * @param input Borrowed readable input with at least the effective block length; retain its owner.
 * @param value Signed 64-bit target; matching follows sample-precision integer conversion.
 * @param allocator Callbacks to copy, or NULL for defaults; context remains host-owned and outlives self.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failed edits preserve prior state.
 */
asig_status asig_select_init_from_server(
    asig_select *self,
    const asig_server *server,
    const asig_stream *input,
    int64_t value,
    const asig_allocator *allocator
);

/**
 * @brief Detect transitions for a complete block, then apply configured arithmetic.
 * @param self Initialized object with a live provider; serialize processing and all graph edits.
 */
void asig_select_process(asig_select *self);

/**
 * @brief Replace the input without resetting history or changing scheduling/arithmetic.
 * @param self Initialized object; serialize edits with processing.
 * @param input Borrowed readable stream with at least base.bufsize samples; retain its owner until disconnected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve prior state.
 */
asig_status asig_select_set_input(asig_select *self, const asig_stream *input);

/**
 * @brief Replace the integer target without resetting the preceding input sample.
 * @param self Initialized object; serialize edits with processing.
 * @param value Any signed 64-bit integer; comparison uses its conversion to sample precision.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve prior state.
 */
asig_status asig_select_set_value(asig_select *self, int64_t value);

/**
 * @brief Unregister, release output and clear storage without destroying the input provider.
 * @param self Initialized, zeroed or destroyed storage, or NULL; disconnect downstream consumers first.
 */
void asig_select_destroy(asig_select *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_SELECT_H
