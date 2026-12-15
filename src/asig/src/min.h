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

/** @file min.h
 * @brief Select the smaller input or comparison sample; unordered comparisons select the comparison value.
 * Owns output and borrows input/control streams. Keep storage stable and serialize access.
 * Use base for scheduling, routing and arithmetic. Scalar controls narrow to sample precision when processing.
 * Defaults are comp 0.5.
 */

#ifndef ASIG_MIN_H
#define ASIG_MIN_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Outputs the minimum of two values.
 *
 * Owns output and stream; borrows input. Keep initialized storage at a stable address, serialize all
 * access, and use the asig_object interface on base for scheduling, routing and output arithmetic.
 * Ties and unordered comparisons select the comparison value, preserving its signed zero or NaN.
 * The scalar comparison value narrows to sample precision during processing.
 *
 * Owned per-sample minimum selector using a strict less-than comparison.
 */
typedef struct asig_min
{
    asig_object base; /**< Owned output, stream, configuration and arithmetic state. */
    const asig_stream *input; /**< Borrowed input; keep its descriptor and samples alive while connected. */
    double comp; /**< Stored scalar comp. */
    const asig_stream *comp_stream; /**< Borrowed per-sample control or NULL. */
    void (*kernel)(struct asig_min *self); /**< Cached processing kernel. */
} asig_min;

/**
 * @brief Allocate cleared output and initialize an inactive, unregistered processor.
 * @param self Uninitialized storage, safe to destroy after any returned status; destroy before reinitializing.
 * @param sample_rate Finite positive sample rate in Hz, representable by native configuration.
 * @param frames Positive block size in samples.
 * @param input Borrowed initialized input with at least frames valid samples, kept alive while connected.
 * @param allocator Copied allocator callbacks or NULL for defaults; its context must outlive the processor.
 * @retval ASIG_OK Initialized with output multiplier 1 and offset 0.
 * @retval ASIG_INVALID_ARGUMENT Invalid storage, rate, frames, input or allocator.
 * @retval ASIG_OUT_OF_MEMORY Output allocation failed.
 */
asig_status asig_min_init(
    asig_min *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Initialize using a snapshot of a server's effective rate and block size, without registration.
 * @param self Uninitialized storage, safe to destroy on failure; destroy before reinitializing.
 * @param server Initialized server; later server configuration changes do not affect this processor.
 * @param input Borrowed input with at least the effective block size in samples; keep alive while connected.
 * @param allocator Copied allocator or NULL for defaults; its context must outlive the processor.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY, as for the explicit initializer.
 */
asig_status asig_min_init_from_server(
    asig_min *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Unregister the stream, free output and clear state; repeated destruction is safe.
 * @param self Initialized, zero-initialized or failed-initialization storage, or NULL. Disconnect consumers first.
 * Borrowed sources are neither destroyed nor retained. Output and stream pointers become invalid.
 */
void asig_min_destroy(asig_min *self);

/**
 * @brief Replace the input without changing scheduling or output arithmetic.
 * @param self Initialized processor.
 * @param input Borrowed initialized stream with at least base.bufsize samples, nonoverlapping with output.
 * Keep its descriptor and samples alive throughout every processing call while connected.
 * @retval ASIG_OK The input was replaced.
 * @retval ASIG_INVALID_ARGUMENT Invalid self, NULL or short input, or input using this processor's output;
 * the existing input remains unchanged.
 */
asig_status asig_min_set_input(asig_min *self, const asig_stream *input);

/**
 * @brief Transform one complete block, then apply the base object's output arithmetic.
 * @param self Initialized processor with a live, nonoverlapping input buffer of at least base.bufsize samples.
 * Writes exactly base.bufsize samples to base.data without allocating or checking stream activity.
 * Its owned stream is base.stream; both output and stream remain valid until destruction.
 */
void asig_min_process(asig_min *self);

/**
 * @brief Select scalar comp and disconnect its control stream without changing other state.
 * @param self Initialized processor.
 * @param value Dimensionless comparison value. All IEEE values are accepted; comparisons retain their order.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT for invalid storage, preserving previous state.
 */
asig_status asig_min_set_comp(asig_min *self, double value);

/**
 * @brief Select per-sample comp control, retaining the scalar.
 * @param self Initialized processor.
 * @param source Borrowed readable block-sized stream, or NULL to restore scalar mode.
 * Its descriptor and samples must remain alive while connected; values use set_comp units and semantics.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT preserving the previous source and mode.
 */
asig_status asig_min_set_comp_stream(asig_min *self, const asig_stream *source);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_MIN_H
