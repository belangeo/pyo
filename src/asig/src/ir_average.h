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

/** @file ir_average.h
 * @brief IRAverage direct FIR processing and prepared impulse design.
 */

#ifndef ASIG_IR_AVERAGE_H
#define ASIG_IR_AVERAGE_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Moving average filter using circular convolution.
 *
 * IRAverage uses circular convolution to implement an average filter. This filter is designed to reduce
 * the noise in the input signal while keeping as much as possible the step response of the original
 * signal. User can defined the length, in samples, of the impulse response, also known as the filter
 * kernel. This controls the ratio of removed noise vs the fidelity of the original step response.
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
    int size; /**< Positive ring/impulse length in samples. */
    int count; /**< Ring read position, initially zero. */
    asig_sample *input_tmp; /**< Owned zero-initialized circular input history. */
    int order; /**< Fixed even filter order; size is order + 1. */
    asig_sample *impulse; /**< Owned prepared impulse response. */
} asig_ir_average;

/**
 * @brief Initialize inactive, unregistered state with zero history and unit output arithmetic.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples.
 * @param input Borrowed readable stream with at least frames samples; its owner must remain alive.
 * @param order Positive filter order no greater than INT_MAX - 2; odd values round upward to even. Size is order + 1.
 * @param allocator Copied callbacks or NULL for defaults; its context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid inputs/dimensions, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_ir_average_init(
    asig_ir_average *self,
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
asig_status asig_ir_average_init_from_server(
    asig_ir_average *self,
    const asig_server *server,
    const asig_stream *input,
    int order,
    const asig_allocator *allocator
);

/**
 * @brief Unregister, free owned memory and clear state; repeated calls are safe.
 * @param self Initialized, zero-initialized or failed state, or NULL. Disconnect consumers first.
 */
void asig_ir_average_destroy(asig_ir_average *self);

/**
 * @brief Replace the input without resetting circular history or impulse configuration.
 * @param self Initialized processor.
 * @param input Borrowed readable stream of at least base.bufsize samples; must not alias output.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT preserving the previous source.
 */
asig_status asig_ir_average_set_input(asig_ir_average *self, const asig_stream *input);

/**
 * @brief Process one complete block and apply output arithmetic without allocating.
 * @param self Initialized processor with live sources; direct calls ignore stream activity.
 * Uses the prepared normalized Blackman impulse; stop/play retain circular input history.
 * Output and stream are self->base.data and self->base.stream and remain valid until destruction.
 */
void asig_ir_average_process(asig_ir_average *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_IR_AVERAGE_H
