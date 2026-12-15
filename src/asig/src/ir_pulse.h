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

/** @file ir_pulse.h
 * @brief IRPulse direct FIR processing and prepared impulse design.
 */

#ifndef ASIG_IR_PULSE_H
#define ASIG_IR_PULSE_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Comb-like filter using circular convolution.
 *
 * IRPulse uses circular convolution to implement standard comb-like filters consisting of an harmonic
 * series with fundamental `freq` and a comb filter with the first notch at `bw` frequency. The `type`
 * parameter defines variations of this pattern. User can defined the length, in samples, of the impulse
 * response, also known as the filter kernel.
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
    double freq; /**< Stored scalar freq; narrowed to sample precision when processing. */
    const asig_stream *freq_stream; /**< Borrowed control using sample zero, or NULL for scalar mode. */
    double bandwidth; /**< Stored scalar bandwidth; narrowed to sample precision when processing. */
    const asig_stream *bandwidth_stream; /**< Borrowed control using sample zero, or NULL for scalar mode. */
    int size; /**< Positive ring/impulse length in samples. */
    int count; /**< Ring read position, initially zero. */
    asig_sample *input_tmp; /**< Owned zero-initialized circular input history. */
    int order; /**< Fixed even filter order; size is order + 1. */
    asig_sample *impulse; /**< Owned prepared impulse response. */
    int filter_type; /**< Filter design selector; see set_type. */
    int changed; /**< Set when a type change requires impulse preparation. */
    asig_sample last_freq; /**< Last processed freq, initially -1. */
    asig_sample last_bandwidth; /**< Last processed bandwidth, initially -1. */
} asig_ir_pulse;

/**
 * @brief Initialize inactive, unregistered state with zero history and unit output arithmetic.
 * Frequency defaults to 500 Hz and bandwidth to 2500 Hz.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples.
 * @param input Borrowed readable stream with at least frames samples; its owner must remain alive.
 * @param order Positive filter order no greater than INT_MAX - 2; odd values round upward to even. Size is order + 1.
 * @param filter_type Design selector. Types 0/1/2/3 select the documented filter variants; see set_type.
 * @param allocator Copied callbacks or NULL for defaults; its context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid inputs/dimensions, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_ir_pulse_init(
    asig_ir_pulse *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int order,
    int filter_type,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registration; defaults and ownership match init.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; later configuration changes do not reconfigure self.
 * @param input Borrowed readable stream with at least the effective block length in samples; its owner must remain alive.
 * @param order Positive filter order no greater than INT_MAX - 2; odd values round upward to even. Size is order + 1.
 * @param filter_type Design selector. Types 0/1/2/3 select the documented filter variants; see set_type.
 * @param allocator Copied callbacks or NULL for defaults; its context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid inputs/dimensions, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_ir_pulse_init_from_server(
    asig_ir_pulse *self,
    const asig_server *server,
    const asig_stream *input,
    int order,
    int filter_type,
    const asig_allocator *allocator
);

/**
 * @brief Unregister, free owned memory and clear state; repeated calls are safe.
 * @param self Initialized, zero-initialized or failed state, or NULL. Disconnect consumers first.
 */
void asig_ir_pulse_destroy(asig_ir_pulse *self);

/**
 * @brief Replace the input without resetting circular history or impulse configuration.
 * @param self Initialized processor.
 * @param input Borrowed readable stream of at least base.bufsize samples; must not alias output.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT preserving the previous source.
 */
asig_status asig_ir_pulse_set_input(asig_ir_pulse *self, const asig_stream *input);

/**
 * @brief Process one complete block and apply output arithmetic without allocating.
 * @param self Initialized processor with live sources; direct calls ignore stream activity.
 * Impulses update from sample zero of connected controls only when their sample-precision values change.
 * Output and stream are self->base.data and self->base.stream and remain valid until destruction.
 * A control block that cannot yield positive, representable integer periods emits raw zeros and holds
 * impulse/history/cache state until valid controls resume. Output arithmetic still applies to that block.
 */
void asig_ir_pulse_process(asig_ir_pulse *self);

/**
 * @brief Store scalar freq and disconnect its audio control, retaining history.
 * @param self Initialized processor.
 * @param value Frequency in Hz. Values below 1 use 1 Hz; other values above Nyquist use Nyquist.
 * NaN scalars are rejected to protect integer period calculations; infinite values follow the frequency/bandwidth bounds.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT without changing previous state.
 */
asig_status asig_ir_pulse_set_freq(asig_ir_pulse *self, double value);

/**
 * @brief Select sample-zero control for freq, retaining the stored scalar and history.
 * @param self Initialized processor.
 * @param source Borrowed readable stream of at least base.bufsize samples, or NULL to restore scalar.
 * Keep the provider alive while connected. Values use set_freq units and clamping.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT preserving the previous source.
 */
asig_status asig_ir_pulse_set_freq_stream(asig_ir_pulse *self, const asig_stream *source);

/**
 * @brief Store scalar bandwidth and disconnect its audio control, retaining history.
 * @param self Initialized processor.
 * @param value Bandwidth in Hz. Values below 1 use 1 Hz; other values above Nyquist use Nyquist.
 * NaN scalars are rejected to protect integer period calculations; infinite values follow the frequency/bandwidth bounds.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT without changing previous state.
 */
asig_status asig_ir_pulse_set_bandwidth(asig_ir_pulse *self, double value);

/**
 * @brief Select sample-zero control for bandwidth, retaining the stored scalar and history.
 * @param self Initialized processor.
 * @param source Borrowed readable stream of at least base.bufsize samples, or NULL to restore scalar.
 * Keep the provider alive while connected. Values use set_bandwidth units and clamping.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT preserving the previous source.
 */
asig_status asig_ir_pulse_set_bandwidth_stream(asig_ir_pulse *self, const asig_stream *source);

/**
 * @brief Change the design selector; the next processed block refreshes the impulse without clearing history.
 * @param self Initialized processor.
 * @param value Selector: 0 pulse, 1 lowpass pulse, 2 odd pulse, 3 odd lowpass pulse; other integers retain the previous impulse.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT for invalid storage.
 */
asig_status asig_ir_pulse_set_type(asig_ir_pulse *self, int value);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_IR_PULSE_H
