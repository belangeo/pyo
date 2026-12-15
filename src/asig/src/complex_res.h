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

/** @file complex_res.h
 * @brief ComplexRes native filtering and persistent history.
 */
#ifndef ASIG_COMPLEX_RES_H
#define ASIG_COMPLEX_RES_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Complex one-pole resonator filter.
 *
 * ComplexRes implements a resonator derived from a complex multiplication, which is very similar to a
 * digital filter.
 *
 * Initialize before use, keep storage at a stable address, and serialize all access.
 * Borrowed source owners must remain alive until disconnected. Use base for scheduling and arithmetic.
 *
 * Owned ComplexRes state with borrowed sources and cached dispatch.
 */
typedef struct asig_complex_res
{
    asig_object base; /**< Owned output, arithmetic, stream and fixed configuration. */
    void (*process)(struct asig_complex_res *self); /**< Cached processing kernel. */
    const asig_stream *input; /**< Borrowed readable audio source; owner outlives connection. */
    double freq; /**< Frequency in Hz; scalar default 1000. */
    const asig_stream *freq_stream; /**< Optional borrowed control source. */
    double decay; /**< Decay time in seconds; scalar default .25. */
    const asig_stream *decay_stream; /**< Optional borrowed control source. */
    asig_sample last_freq; /**< Persistent filter state. */
    asig_sample last_decay; /**< Persistent filter state. */
    asig_sample one_on_sr; /**< Persistent filter state. */
    asig_sample res; /**< Persistent filter state. */
    asig_sample norm; /**< Persistent filter state. */
    asig_sample coeffx; /**< Persistent filter state. */
    asig_sample coeffy; /**< Persistent filter state. */
    asig_sample x; /**< Persistent filter state. */
    asig_sample y; /**< Persistent filter state. */
} asig_complex_res;

/**
 * @brief Initialize an inactive, unregistered ComplexRes with zero history and unit output arithmetic.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive rate in Hz.
 * @param frames Positive block size in samples.
 * @param input Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_complex_res_init(
    asig_complex_res *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registering a stream.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param server Initialized server; later configuration changes do not reconfigure this object.
 * @param input Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_complex_res_init_from_server(
    asig_complex_res *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and free owned storage; disconnect consumers first.
 * @param self Initialized, zeroed, or destroyed storage; NULL is accepted.
 */
void asig_complex_res_destroy(asig_complex_res *self);

/**
 * @brief Process one block and apply cached output arithmetic without allocation.
 * @param self Initialized processor with live borrowed sources; serialize processing and edits.
 */
void asig_complex_res_process(asig_complex_res *self);

/**
 * @brief Replace the borrowed input connection without resetting history.
 * @param self Initialized processor.
 * @param input Readable stream of at least base.bufsize samples; owner must outlive the connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_complex_res_set_input(asig_complex_res *self, const asig_stream *input);

/**
 * @brief Set a scalar or borrowed audio control without resetting history.
 * @param self Initialized processor.
 * @param value Frequency in Hz. Used when source is NULL; processing retains the filter equations and clamps.
 * @param source Optional readable stream of at least base.bufsize samples; owner outlives the connection. Audio values are read for every sample.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_complex_res_set_freq(asig_complex_res *self, double value, const asig_stream *source);

/**
 * @brief Set a scalar or borrowed audio control without resetting history.
 * @param self Initialized processor.
 * @param value Decay time in seconds. Used when source is NULL; processing retains the filter equations and clamps.
 * @param source Optional readable stream of at least base.bufsize samples; owner outlives the connection. Audio values are read for every sample.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_complex_res_set_decay(asig_complex_res *self, double value, const asig_stream *source);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_COMPLEX_RES_H
