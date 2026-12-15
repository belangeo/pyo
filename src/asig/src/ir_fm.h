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

/** @file ir_fm.h
 * @brief IRFM direct FIR processing and prepared impulse design.
 */

#ifndef ASIG_IR_FM_H
#define ASIG_IR_FM_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Filters a signal with a frequency modulation spectrum using circular convolution.
 *
 * IRFM uses circular convolution to implement filtering with a frequency modulation spectrum. User can
 * defined the length, in samples, of the impulse response, also known as the filter kernel. The higher
 * the `order`, the narrower the bandwidth around each of the FM components.
 *
 * Keep initialized storage at a stable address and serialize processing, setters and destruction.
 * Borrowed descriptors and owners must remain alive while connected. Use base for arithmetic and scheduling.
 * Processing reads circular history before writing current input, preserving a one-sample input delay.
 *
 * Owned direct convolution state with borrowed input/control sources.
 */
typedef struct
{
    asig_object base; /**< Owned output, stream, configuration and arithmetic. */
    const asig_stream *input; /**< Borrowed audio source, kept alive while connected. */
    double carrier; /**< Stored scalar carrier; narrowed to sample precision when processing. */
    const asig_stream *carrier_stream; /**< Borrowed control using sample zero, or NULL for scalar mode. */
    double ratio; /**< Stored scalar ratio; narrowed to sample precision when processing. */
    const asig_stream *ratio_stream; /**< Borrowed control using sample zero, or NULL for scalar mode. */
    double index; /**< Stored scalar index; narrowed to sample precision when processing. */
    const asig_stream *index_stream; /**< Borrowed control using sample zero, or NULL for scalar mode. */
    int size; /**< Positive ring/impulse length in samples. */
    int count; /**< Ring read position, initially zero. */
    asig_sample *input_tmp; /**< Owned zero-initialized circular input history. */
    int order; /**< Fixed even filter order; size is order + 1. */
    asig_sample *impulse; /**< Owned prepared impulse response. */
    asig_sample last_carrier; /**< Last processed carrier, initially -1. */
    asig_sample last_ratio; /**< Last processed ratio, initially -1. */
    asig_sample last_index; /**< Last processed index, initially -1. */
} asig_ir_fm;

/**
 * @brief Initialize inactive, unregistered state with zero history and unit output arithmetic.
 * Carrier defaults to 1000 Hz, ratio to 0.5 and index to 3.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples.
 * @param input Borrowed readable stream with at least frames samples; its owner must remain alive.
 * @param order Positive filter order no greater than INT_MAX - 2; odd values round upward to even. Size is order + 1.
 * @param allocator Copied callbacks or NULL for defaults; its context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid inputs/dimensions, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_ir_fm_init(
    asig_ir_fm *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int order,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registration; defaults and ownership match init.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; later configuration changes do not reconfigure self.
 * @param input Borrowed readable stream with at least the effective block length in samples; its owner must remain alive.
 * @param order Positive filter order no greater than INT_MAX - 2; odd values round upward to even. Size is order + 1.
 * @param allocator Copied callbacks or NULL for defaults; its context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid inputs/dimensions, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_ir_fm_init_from_server(
    asig_ir_fm *self,
    const asig_server *server,
    const asig_stream *input,
    int order,
    const asig_allocator *allocator
);

/**
 * @brief Unregister, free owned memory and clear state; repeated calls are safe.
 * @param self Initialized, zero-initialized or failed state, or NULL. Disconnect consumers first.
 */
void asig_ir_fm_destroy(asig_ir_fm *self);

/**
 * @brief Replace the input without resetting circular history or impulse configuration.
 * @param self Initialized processor.
 * @param input Borrowed readable stream of at least base.bufsize samples; must not alias output.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT preserving the previous source.
 */
asig_status asig_ir_fm_set_input(asig_ir_fm *self, const asig_stream *input);

/**
 * @brief Process one complete block and apply output arithmetic without allocating.
 * @param self Initialized processor with live sources; direct calls ignore stream activity.
 * Impulses update from sample zero of connected controls only when their sample-precision values change.
 * Output and stream are self->base.data and self->base.stream and remain valid until destruction.
 */
void asig_ir_fm_process(asig_ir_fm *self);

/**
 * @brief Store scalar carrier and disconnect its audio control, retaining history.
 * @param self Initialized processor.
 * @param value Carrier frequency in Hz, processed at 1 Hz below 1 and at Nyquist above Nyquist.
 * Nonfinite values follow the original floating-point equations.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT without changing previous state.
 */
asig_status asig_ir_fm_set_carrier(asig_ir_fm *self, double value);

/**
 * @brief Select sample-zero control for carrier, retaining the stored scalar and history.
 * @param self Initialized processor.
 * @param source Borrowed readable stream of at least base.bufsize samples, or NULL to restore scalar.
 * Keep the provider alive while connected. Values use set_carrier units and clamping.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT preserving the previous source.
 */
asig_status asig_ir_fm_set_carrier_stream(asig_ir_fm *self, const asig_stream *source);

/**
 * @brief Store scalar ratio and disconnect its audio control, retaining history.
 * @param self Initialized processor.
 * @param value Dimensionless modulator/carrier ratio, floored at 0.0001 and otherwise capped at Nyquist.
 * Nonfinite values follow the original floating-point equations.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT without changing previous state.
 */
asig_status asig_ir_fm_set_ratio(asig_ir_fm *self, double value);

/**
 * @brief Select sample-zero control for ratio, retaining the stored scalar and history.
 * @param self Initialized processor.
 * @param source Borrowed readable stream of at least base.bufsize samples, or NULL to restore scalar.
 * Keep the provider alive while connected. Values use set_ratio units and clamping.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT preserving the previous source.
 */
asig_status asig_ir_fm_set_ratio_stream(asig_ir_fm *self, const asig_stream *source);

/**
 * @brief Store scalar index and disconnect its audio control, retaining history.
 * @param self Initialized processor.
 * @param value Dimensionless modulation index; negative values process as zero.
 * Nonfinite values follow the original floating-point equations.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT without changing previous state.
 */
asig_status asig_ir_fm_set_index(asig_ir_fm *self, double value);

/**
 * @brief Select sample-zero control for index, retaining the stored scalar and history.
 * @param self Initialized processor.
 * @param source Borrowed readable stream of at least base.bufsize samples, or NULL to restore scalar.
 * Keep the provider alive while connected. Values use set_index units and clamping.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT preserving the previous source.
 */
asig_status asig_ir_fm_set_index_stream(asig_ir_fm *self, const asig_stream *source);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_IR_FM_H
