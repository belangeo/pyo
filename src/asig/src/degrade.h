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

/** @file degrade.h
 * @brief Held-sample rate and bit-depth reduction with native arithmetic and scheduling.
 */

#ifndef ASIG_DEGRADE_H
#define ASIG_DEGRADE_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Quantization and sample holding with owned output and borrowed sources.
 * Keep initialized storage at a stable address and all connected input/control streams and buffers alive
 * while connected. Serialize processing and mutation. Use the asig_object interface on base for output
 * arithmetic, routing and scheduling. Stop/play preserve the held value and sample counter.
 */
typedef struct asig_degrade asig_degrade;

/**
 * @brief Signal quality reducer.
 *
 * Degrade takes an audio signal and reduces the sampling rate and/or bit-depth as specified.
 *
 * Public state; change controls and connections through the setters.
 */
struct asig_degrade
{
    asig_object base; /**< Owned output, stream, configuration and arithmetic state. */
    const asig_stream *input; /**< Borrowed input with at least base.bufsize samples. */
    double bit_depth; /**< Stored scalar amplitude resolution in bits, initially 16. */
    double sr_scale; /**< Stored scalar sampling-rate factor, initially 1. */
    const asig_stream *bit_depth_stream; /**< Borrowed bit-depth control or NULL for scalar mode. */
    const asig_stream *sr_scale_stream; /**< Borrowed sample-rate control or NULL for scalar mode. */
    asig_sample value; /**< Most recently quantized sample, initially zero. */
    int samps_count; /**< Samples elapsed since the most recent held-value update, initially zero. */
    void (*kernel)(asig_degrade *self); /**< Cached callback for the four scalar/audio control modes. */
};

/**
 * @brief Allocate cleared output and initialize inactive, unregistered processing.
 * @param self Uninitialized storage; destroy before reinitializing. Failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block size in samples.
 * @param input Borrowed initialized stream with at least frames samples; keep alive while connected.
 * @param allocator Copied callbacks or NULL for defaults; its context must outlive the processor.
 * @retval ASIG_OK Initialized with bit depth 16, rate scale 1, multiplier 1 and offset zero.
 * @retval ASIG_INVALID_ARGUMENT Invalid storage, rate, dimensions, input or allocator.
 * @retval ASIG_OUT_OF_MEMORY Output allocation failed.
 */
asig_status asig_degrade_init(
    asig_degrade *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot a server's effective sample rate and block size without registering the processor.
 * @param self Uninitialized storage, safe to destroy on failure; destroy before reinitializing.
 * @param server Initialized server; later configuration changes do not reconfigure this processor.
 * @param input Borrowed input with at least the effective block size in samples; keep alive while connected.
 * @param allocator Copied allocator or NULL for defaults; its context must outlive the processor.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY, as for the explicit initializer.
 */
asig_status asig_degrade_init_from_server(
    asig_degrade *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Unregister, free output and clear state; repeated destruction is safe.
 * @param self Initialized, zero-initialized or failed-initialization storage, or NULL.
 * Disconnect consumers before destruction. Borrowed source storage remains owned by the caller.
 */
void asig_degrade_destroy(asig_degrade *self);

/**
 * @brief Replace the input while preserving the held value and sample counter.
 * @param self Initialized processor.
 * @param input Borrowed initialized stream with at least base.bufsize samples, nonoverlapping with output.
 * Keep its descriptor and data alive while connected.
 * @return ASIG_OK on success; ASIG_INVALID_ARGUMENT preserves the previous connection.
 */
asig_status asig_degrade_set_input(asig_degrade *self, const asig_stream *input);

/**
 * @brief Store scalar bit depth and disconnect its audio control without clearing history.
 * @param self Initialized processor.
 * @param value Amplitude resolution in bits, narrowed to sample precision and clamped to [1, 32] while
 * processing. Infinities clamp to the corresponding endpoint; NaN is rejected. Fractional bits are allowed.
 * @return ASIG_OK on success; ASIG_INVALID_ARGUMENT preserves scalar, source and mode.
 */
asig_status asig_degrade_set_bit_depth(asig_degrade *self, double value);

/**
 * @brief Select a borrowed bit-depth control, retaining the stored scalar and held-sample history.
 * @param self Initialized processor.
 * @param source Initialized stream of at least base.bufsize bit-depth samples, or NULL for scalar mode.
 * Keep descriptor and data alive while connected; its buffer must not overlap this processor's output.
 * Audio bit depth is sampled only when a held value is updated. Values clamp to [1, 32]; NaN uses 16 bits.
 * @return ASIG_OK on success; ASIG_INVALID_ARGUMENT preserves source and mode.
 */
asig_status asig_degrade_set_bit_depth_stream(asig_degrade *self, const asig_stream *source);

/**
 * @brief Store scalar sample-rate scale and disconnect its audio control without clearing history.
 * @param self Initialized processor.
 * @param value Dimensionless relative sample rate, narrowed to sample precision and clamped to [1/1024, 1]
 * while processing. Infinities clamp to the corresponding endpoint; NaN is rejected. The update interval is
 * truncate(base.sr / sample_precision(base.sr * scale)), retaining the specified operation order.
 * @return ASIG_OK on success; ASIG_INVALID_ARGUMENT preserves scalar, source and mode.
 */
asig_status asig_degrade_set_sr_scale(asig_degrade *self, double value);

/**
 * @brief Select a borrowed per-sample sample-rate control without clearing held-sample history.
 * @param self Initialized processor.
 * @param source Initialized stream of at least base.bufsize relative-rate samples, or NULL for scalar mode.
 * Keep descriptor and data alive while connected; its buffer must not overlap this processor's output.
 * Values use the scalar setter's clamping; NaN uses scale 1. The existing counter is compared against each
 * newly calculated interval, without restarting it when the control changes.
 * @return ASIG_OK on success; ASIG_INVALID_ARGUMENT preserves source and mode.
 */
asig_status asig_degrade_set_sr_scale_stream(asig_degrade *self, const asig_stream *source);

/**
 * @brief Process one complete block without allocation and apply output arithmetic.
 * @param self Initialized processor with live input/control buffers containing at least base.bufsize samples.
 * Processing ignores stream activity and writes base.bufsize samples to base.data; the owned scheduling
 * stream is base.stream. Both remain valid until destruction. Quantization uses the integer part of
 * input * pow(2, bits - 1) + 0.5, retaining its asymmetric treatment of negative input. Nonfinite or out-of-range
 * integer conversions update the held value to zero; unusable hold intervals use one sample. Defined finite
 * conversions retain their original operation order, narrowing and truncation.
 */
void asig_degrade_process(asig_degrade *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_DEGRADE_H
