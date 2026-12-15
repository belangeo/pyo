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

/** @file biquadx.h
 * @brief Biquadx native filtering and persistent history.
 */
#ifndef ASIG_BIQUADX_H
#define ASIG_BIQUADX_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief A multi-stages sweepable general purpose biquadratic digital filter.
 *
 * Biquadx is equivalent to a filter consisting of more layers of Biquad with the same arguments,
 * serially connected. It is faster than using a large number of instances of the Biquad object, It uses
 * less memory and allows filters with sharper cutoff.
 *
 * The first processed input sample seeds all cascade memories. Stage replacement restarts this
 * initialization.
 * Initialize before use, keep storage at a stable address, and serialize all access.
 * Borrowed source owners must remain alive until disconnected. Use base for scheduling and arithmetic.
 *
 * Owned Biquadx state with borrowed sources and cached dispatch.
 */
typedef struct asig_biquadx
{
    asig_object base; /**< Owned output, arithmetic, stream and fixed configuration. */
    void (*process)(struct asig_biquadx *self); /**< Cached processing kernel. */
    const asig_stream *input; /**< Borrowed readable audio source; owner outlives connection. */
    double freq; /**< Frequency in Hz; scalar default 1000. */
    const asig_stream *freq_stream; /**< Optional borrowed control source. */
    double q; /**< Resonance/Q factor; scalar default 1. */
    const asig_stream *q_stream; /**< Optional borrowed control source. */
    void (*coeffs_func_ptr)(struct asig_biquadx *self); /**< Cached coefficient kernel. */
    int init; /**< Persistent filter state. */
    int filtertype; /**< Persistent filter state. */
    int stages; /**< Persistent filter state. */
    asig_sample nyquist; /**< Persistent filter state. */
    asig_sample *x1; /**< Owned workspace. */
    asig_sample *x2; /**< Owned workspace. */
    asig_sample *y1; /**< Owned workspace. */
    asig_sample *y2; /**< Owned workspace. */
    asig_sample c; /**< Persistent filter state. */
    asig_sample w0; /**< Persistent filter state. */
    asig_sample alpha; /**< Persistent filter state. */
    asig_sample b0; /**< Persistent filter state. */
    asig_sample b1; /**< Persistent filter state. */
    asig_sample b2; /**< Persistent filter state. */
    asig_sample a0; /**< Persistent filter state. */
    asig_sample a1; /**< Persistent filter state. */
    asig_sample a2; /**< Persistent filter state. */
    asig_sample *storage; /**< Owned contiguous workspace allocation. */
} asig_biquadx;

/**
 * @brief Initialize an inactive, unregistered Biquadx with zero history and unit output arithmetic.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive rate in Hz.
 * @param frames Positive block size in samples.
 * @param input Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param filtertype Response selector: 0 through 4 (low/high/band pass, band stop, allpass).
 * @param stages Positive cascade/band count; allocation products and doubled indices must fit native limits.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_biquadx_init(
    asig_biquadx *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int filtertype,
    int stages,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registering a stream.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param server Initialized server; later configuration changes do not reconfigure this object.
 * @param input Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param filtertype Response selector: 0 through 4 (low/high/band pass, band stop, allpass).
 * @param stages Positive cascade/band count; allocation products and doubled indices must fit native limits.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_biquadx_init_from_server(
    asig_biquadx *self,
    const asig_server *server,
    const asig_stream *input,
    int filtertype,
    int stages,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and free owned storage; disconnect consumers first.
 * @param self Initialized, zeroed, or destroyed storage; NULL is accepted.
 */
void asig_biquadx_destroy(asig_biquadx *self);

/**
 * @brief Process one block and apply cached output arithmetic without allocation.
 * @param self Initialized processor with live borrowed sources; serialize processing and edits.
 */
void asig_biquadx_process(asig_biquadx *self);

/**
 * @brief Replace the borrowed input connection without resetting history.
 * @param self Initialized processor.
 * @param input Readable stream of at least base.bufsize samples; owner must outlive the connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_biquadx_set_input(asig_biquadx *self, const asig_stream *input);

/**
 * @brief Set a scalar or borrowed audio control without resetting history.
 * @param self Initialized processor.
 * @param value Frequency in Hz. Used when source is NULL; processing retains the filter equations and clamps.
 * @param source Optional readable stream of at least base.bufsize samples; owner outlives the connection. Audio values are read for every sample.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_biquadx_set_freq(asig_biquadx *self, double value, const asig_stream *source);

/**
 * @brief Set a scalar or borrowed audio control without resetting history.
 * @param self Initialized processor.
 * @param value Resonance/Q factor. Used when source is NULL; processing retains the filter equations and clamps.
 * @param source Optional readable stream of at least base.bufsize samples; owner outlives the connection. Audio values are read for every sample.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_biquadx_set_q(asig_biquadx *self, double value, const asig_stream *source);

/**
 * @brief Select the coefficient kernel without resetting history.
 * @param self Initialized processor.
 * @param filtertype Response selector: 0 through 4 (low/high/band pass, band stop, allpass).
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves state.
 */
asig_status asig_biquadx_set_type(asig_biquadx *self, int filtertype);

/**
 * @brief Replace workspace atomically and reset history using the current controls.
 * @param self Initialized processor.
 * @param stages Positive stages; checked allocation products and indices must fit native limits.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure preserves all state.
 */
asig_status asig_biquadx_set_stages(asig_biquadx *self, int stages);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_BIQUADX_H
