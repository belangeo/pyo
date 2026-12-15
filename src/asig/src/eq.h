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

/** @file eq.h
 * @brief EQ native filtering and persistent history.
 */
#ifndef ASIG_EQ_H
#define ASIG_EQ_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Equalizer filter.
 *
 * EQ is a biquadratic digital filter designed for equalization. It provides peak/notch and
 * lowshelf/highshelf filters for building parametric equalizers.
 *
 * Response IDs select peak, low-shelf or high-shelf equalization. The first processed input sample seeds
 * recursive memories.
 * Initialize before use, keep storage at a stable address, and serialize all access.
 * Borrowed source owners must remain alive until disconnected. Use base for scheduling and arithmetic.
 *
 * Owned EQ state with borrowed sources and cached dispatch.
 */
typedef struct asig_eq
{
    asig_object base; /**< Owned output, arithmetic, stream and fixed configuration. */
    void (*process)(struct asig_eq *self); /**< Cached processing kernel. */
    const asig_stream *input; /**< Borrowed readable audio source; owner outlives connection. */
    double freq; /**< Frequency in Hz; scalar default 1000. */
    const asig_stream *freq_stream; /**< Optional borrowed control source. */
    double q; /**< Resonance/Q factor; scalar default 1. */
    const asig_stream *q_stream; /**< Optional borrowed control source. */
    double boost; /**< Gain in dB; scalar default -3.0. */
    const asig_stream *boost_stream; /**< Optional borrowed control source. */
    void (*coeffs_func_ptr)(struct asig_eq *self); /**< Cached coefficient kernel. */
    int init; /**< Persistent filter state. */
    int filtertype; /**< Persistent filter state. */
    asig_sample nyquist; /**< Persistent filter state. */
    asig_sample two_pi_over_sr; /**< Persistent filter state. */
    asig_sample x1; /**< Persistent filter state. */
    asig_sample x2; /**< Persistent filter state. */
    asig_sample y1; /**< Persistent filter state. */
    asig_sample y2; /**< Persistent filter state. */
    asig_sample a; /**< Persistent filter state. */
    asig_sample c; /**< Persistent filter state. */
    asig_sample w0; /**< Persistent filter state. */
    asig_sample alpha; /**< Persistent filter state. */
    asig_sample b0; /**< Persistent filter state. */
    asig_sample b1; /**< Persistent filter state. */
    asig_sample b2; /**< Persistent filter state. */
    asig_sample a0; /**< Persistent filter state. */
    asig_sample a1; /**< Persistent filter state. */
    asig_sample a2; /**< Persistent filter state. */
} asig_eq;

/**
 * @brief Initialize an inactive, unregistered EQ with zero history and unit output arithmetic.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive rate in Hz.
 * @param frames Positive block size in samples.
 * @param input Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param filtertype Response selector: 0 through 2 (peak/low shelf/high shelf).
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_eq_init(
    asig_eq *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int filtertype,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registering a stream.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param server Initialized server; later configuration changes do not reconfigure this object.
 * @param input Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param filtertype Response selector: 0 through 2 (peak/low shelf/high shelf).
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_eq_init_from_server(
    asig_eq *self,
    const asig_server *server,
    const asig_stream *input,
    int filtertype,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and free owned storage; disconnect consumers first.
 * @param self Initialized, zeroed, or destroyed storage; NULL is accepted.
 */
void asig_eq_destroy(asig_eq *self);

/**
 * @brief Process one block and apply cached output arithmetic without allocation.
 * @param self Initialized processor with live borrowed sources; serialize processing and edits.
 */
void asig_eq_process(asig_eq *self);

/**
 * @brief Replace the borrowed input connection without resetting history.
 * @param self Initialized processor.
 * @param input Readable stream of at least base.bufsize samples; owner must outlive the connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_eq_set_input(asig_eq *self, const asig_stream *input);

/**
 * @brief Set a scalar or borrowed audio control without resetting history.
 * @param self Initialized processor.
 * @param value Frequency in Hz. Used when source is NULL; processing retains the filter equations and clamps.
 * @param source Optional readable stream of at least base.bufsize samples; owner outlives the connection. Audio values are read for every sample.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_eq_set_freq(asig_eq *self, double value, const asig_stream *source);

/**
 * @brief Set a scalar or borrowed audio control without resetting history.
 * @param self Initialized processor.
 * @param value Resonance/Q factor. Used when source is NULL; processing retains the filter equations and clamps.
 * @param source Optional readable stream of at least base.bufsize samples; owner outlives the connection. Audio values are read for every sample.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_eq_set_q(asig_eq *self, double value, const asig_stream *source);

/**
 * @brief Set a scalar or borrowed audio control without resetting history.
 * @param self Initialized processor.
 * @param value Gain in dB. Used when source is NULL; processing retains the filter equations and clamps.
 * @param source Optional readable stream of at least base.bufsize samples; owner outlives the connection. Audio values are read for every sample.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_eq_set_boost(asig_eq *self, double value, const asig_stream *source);

/**
 * @brief Select the coefficient kernel without resetting history.
 * @param self Initialized processor.
 * @param filtertype Response selector: 0 through 2 (peak/low shelf/high shelf).
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves state.
 */
asig_status asig_eq_set_type(asig_eq *self, int filtertype);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_EQ_H
