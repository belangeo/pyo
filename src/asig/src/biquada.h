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

/** @file biquada.h
 * @brief Biquada native filtering and persistent history.
 */
#ifndef ASIG_BIQUADA_H
#define ASIG_BIQUADA_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief A general purpose biquadratic digital filter (floating-point arguments).
 *
 * A digital biquad filter is a second-order recursive linear filter, containing two poles and two zeros.
 * Biquada is a "Direct Form 1" implementation of a Biquad filter:
 *
 * y[n] = ( b0*x[n] + b1*x[n-1] + b2*x[n-2] - a1*y[n-1] - a2*y[n-2] ) / a0
 *
 * This object is directly controlled via the six coefficients, as floating-point values or audio stream,
 * of the filter. There is no clipping of the values given as coefficients, so, unless you know what you
 * do, it is recommended to use the Biquad object, which is controlled with frequency, Q and type
 * arguments.
 *
 * The default values of the object give a lowpass filter with a 1000 Hz cutoff frequency.
 *
 * Coefficients are dimensionless audio streams, read for every sample. a0 must be nonzero for finite output;
 * singular coefficients retain floating-point results. The first input sample seeds recursive memories.
 * Initialize before use, keep storage at a stable address, and serialize all access.
 * Borrowed source owners must remain alive until disconnected. Use base for scheduling and arithmetic.
 *
 * Owned Biquada state with borrowed sources and cached dispatch.
 */
typedef struct asig_biquada
{
    asig_object base; /**< Owned output, arithmetic, stream and fixed configuration. */
    void (*process)(struct asig_biquada *self); /**< Cached processing kernel. */
    const asig_stream *input; /**< Borrowed readable audio source; owner outlives connection. */
    const asig_stream *b0; /**< Borrowed readable audio source; owner outlives connection. */
    const asig_stream *b1; /**< Borrowed readable audio source; owner outlives connection. */
    const asig_stream *b2; /**< Borrowed readable audio source; owner outlives connection. */
    const asig_stream *a0; /**< Borrowed readable audio source; owner outlives connection. */
    const asig_stream *a1; /**< Borrowed readable audio source; owner outlives connection. */
    const asig_stream *a2; /**< Borrowed readable audio source; owner outlives connection. */
    int init; /**< Persistent filter state. */
    asig_sample x1; /**< Persistent filter state. */
    asig_sample x2; /**< Persistent filter state. */
    asig_sample y1; /**< Persistent filter state. */
    asig_sample y2; /**< Persistent filter state. */
} asig_biquada;

/**
 * @brief Initialize an inactive, unregistered Biquada with zero history and unit output arithmetic.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive rate in Hz.
 * @param frames Positive block size in samples.
 * @param input Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param b0 Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param b1 Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param b2 Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param a0 Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param a1 Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param a2 Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_biquada_init(
    asig_biquada *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_stream *b0,
    const asig_stream *b1,
    const asig_stream *b2,
    const asig_stream *a0,
    const asig_stream *a1,
    const asig_stream *a2,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registering a stream.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param server Initialized server; later configuration changes do not reconfigure this object.
 * @param input Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param b0 Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param b1 Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param b2 Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param a0 Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param a1 Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param a2 Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_biquada_init_from_server(
    asig_biquada *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_stream *b0,
    const asig_stream *b1,
    const asig_stream *b2,
    const asig_stream *a0,
    const asig_stream *a1,
    const asig_stream *a2,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and free owned storage; disconnect consumers first.
 * @param self Initialized, zeroed, or destroyed storage; NULL is accepted.
 */
void asig_biquada_destroy(asig_biquada *self);

/**
 * @brief Process one block and apply cached output arithmetic without allocation.
 * @param self Initialized processor with live borrowed sources; serialize processing and edits.
 */
void asig_biquada_process(asig_biquada *self);

/**
 * @brief Replace the borrowed input connection without resetting history.
 * @param self Initialized processor.
 * @param input Readable stream of at least base.bufsize samples; owner must outlive the connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_biquada_set_input(asig_biquada *self, const asig_stream *input);

/**
 * @brief Replace the borrowed b0 connection without resetting history.
 * @param self Initialized processor.
 * @param b0 Readable stream of at least base.bufsize samples; owner must outlive the connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_biquada_set_b0(asig_biquada *self, const asig_stream *b0);

/**
 * @brief Replace the borrowed b1 connection without resetting history.
 * @param self Initialized processor.
 * @param b1 Readable stream of at least base.bufsize samples; owner must outlive the connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_biquada_set_b1(asig_biquada *self, const asig_stream *b1);

/**
 * @brief Replace the borrowed b2 connection without resetting history.
 * @param self Initialized processor.
 * @param b2 Readable stream of at least base.bufsize samples; owner must outlive the connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_biquada_set_b2(asig_biquada *self, const asig_stream *b2);

/**
 * @brief Replace the borrowed a0 connection without resetting history.
 * @param self Initialized processor.
 * @param a0 Readable stream of at least base.bufsize samples; owner must outlive the connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_biquada_set_a0(asig_biquada *self, const asig_stream *a0);

/**
 * @brief Replace the borrowed a1 connection without resetting history.
 * @param self Initialized processor.
 * @param a1 Readable stream of at least base.bufsize samples; owner must outlive the connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_biquada_set_a1(asig_biquada *self, const asig_stream *a1);

/**
 * @brief Replace the borrowed a2 connection without resetting history.
 * @param self Initialized processor.
 * @param a2 Readable stream of at least base.bufsize samples; owner must outlive the connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_biquada_set_a2(asig_biquada *self, const asig_stream *a2);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_BIQUADA_H
