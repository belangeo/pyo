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

/** @file svf2.h
 * @brief SVF2 native filtering and persistent history.
 */
#ifndef ASIG_SVF2_H
#define ASIG_SVF2_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Second-order state variable filter allowing continuous change of the filter type.
 *
 * This 2-pole multimode filter is described in "The Art of VA Filter Design" by Vadim Zavalishin.
 * Several filter types are available with continuous change between them. The default order, selected by
 * the type control, is:
 *
 * - lowpass
 * - bandpass
 * - highpass
 * - highshelf
 * - bandshelf
 * - lowshelf
 * - notch
 * - peak
 * - allpass
 * - unit gain bandpass
 *
 * Use asig_svf2_set_order() to change the order. The first filter type is also copied to the end of the
 * order so a phase ramp can produce a continuous loop of filter types.
 *
 * Frequency and response position may vary per sample; Q and shelf controls read sample zero and smooth
 * coefficient changes over the block.
 * Initialize before use, keep storage at a stable address, and serialize all access.
 * Nonfinite audio response selectors use response zero.
 * Borrowed source owners must remain alive until disconnected. Use base for scheduling and arithmetic.
 *
 * Owned SVF2 state with borrowed sources and cached dispatch.
 */
typedef struct asig_svf2
{
    asig_object base; /**< Owned output, arithmetic, stream and fixed configuration. */
    void (*process)(struct asig_svf2 *self); /**< Cached processing kernel. */
    const asig_stream *input; /**< Borrowed readable audio source; owner outlives connection. */
    double freq; /**< Frequency in Hz; scalar default 1000. */
    const asig_stream *freq_stream; /**< Optional borrowed control source. */
    double shelf; /**< Shelf gain in dB; scalar default -3.0. */
    const asig_stream *shelf_stream; /**< Optional borrowed control source. */
    double q; /**< Resonance/Q factor; scalar default 1. */
    const asig_stream *q_stream; /**< Optional borrowed control source. */
    double type; /**< Continuous response selector; scalar default 0. */
    const asig_stream *type_stream; /**< Optional borrowed control source. */
    asig_sample one_over_sr; /**< Persistent filter state. */
    asig_sample last_freq; /**< Persistent filter state. */
    asig_sample last_shelf; /**< Persistent filter state. */
    asig_sample last_q; /**< Persistent filter state. */
    asig_sample y1; /**< Persistent filter state. */
    asig_sample y2; /**< Persistent filter state. */
    asig_sample g; /**< Persistent filter state. */
    asig_sample r; /**< Persistent filter state. */
    asig_sample k; /**< Persistent filter state. */
    int order[10]; /**< Persistent filter state. */
} asig_svf2;

/**
 * @brief Initialize an inactive, unregistered SVF2 with zero history and unit output arithmetic.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive rate in Hz.
 * @param frames Positive block size in samples.
 * @param input Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_svf2_init(
    asig_svf2 *self,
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
asig_status asig_svf2_init_from_server(
    asig_svf2 *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and free owned storage; disconnect consumers first.
 * @param self Initialized, zeroed, or destroyed storage; NULL is accepted.
 */
void asig_svf2_destroy(asig_svf2 *self);

/**
 * @brief Process one block and apply cached output arithmetic without allocation.
 * @param self Initialized processor with live borrowed sources; serialize processing and edits.
 */
void asig_svf2_process(asig_svf2 *self);

/**
 * @brief Replace the borrowed input connection without resetting history.
 * @param self Initialized processor.
 * @param input Readable stream of at least base.bufsize samples; owner must outlive the connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_svf2_set_input(asig_svf2 *self, const asig_stream *input);

/**
 * @brief Set a scalar or borrowed audio control without resetting history.
 * @param self Initialized processor.
 * @param value Frequency in Hz. Used when source is NULL; processing retains the filter equations and clamps.
 * @param source Optional readable stream of at least base.bufsize samples; owner outlives the connection. Audio values are read for every sample.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_svf2_set_freq(asig_svf2 *self, double value, const asig_stream *source);

/**
 * @brief Set a scalar or borrowed audio control without resetting history.
 * @param self Initialized processor.
 * @param value Shelf gain in dB. Used when source is NULL; processing retains the filter equations and clamps.
 * @param source Optional readable stream of at least base.bufsize samples; owner outlives the connection. Sample zero is used per block.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_svf2_set_shelf(asig_svf2 *self, double value, const asig_stream *source);

/**
 * @brief Set a scalar or borrowed audio control without resetting history.
 * @param self Initialized processor.
 * @param value Resonance/Q factor. Used when source is NULL; processing retains the filter equations and clamps.
 * @param source Optional readable stream of at least base.bufsize samples; owner outlives the connection. Sample zero is used per block.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_svf2_set_q(asig_svf2 *self, double value, const asig_stream *source);

/**
 * @brief Set a scalar or borrowed audio control without resetting history.
 * @param self Initialized processor.
 * @param value Continuous response selector. Used when source is NULL; processing retains the filter equations and clamps. NaN scalar values are rejected.
 * @param source Optional readable stream of at least base.bufsize samples; owner outlives the connection. Audio values are read for every sample.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_svf2_set_type(asig_svf2 *self, double value, const asig_stream *source);

/**
 * @brief Replace up to ten response indices atomically; remaining entries retain their previous values.
 * @param self Initialized processor.
 * @param order Array of count indices, each from 0 through 9; may be NULL only when count is zero.
 * @param count Number of indices, 0 through 10. Short arrays also close the response cycle after the replaced entries.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the order.
 */
asig_status asig_svf2_set_order(asig_svf2 *self, const int *order, size_t count);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_SVF2_H
