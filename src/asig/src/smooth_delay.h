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

/** @file smooth_delay.h
 * @brief Crossfaded two-tap delay with linear interpolation and feedback.
 */

#ifndef ASIG_SMOOTH_DELAY_H
#define ASIG_SMOOTH_DELAY_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Smoothly changing delay owning its stream, output and guarded delay ring.
 * Keep initialized storage at a stable address and borrowed input/control descriptors and their samples
 * alive while connected. Serialize processing and mutation. Scheduling, routing and output arithmetic use
 * the asig_object interface on base. Stop/play preserve delay history, tap gains and transition timing.
 */
typedef struct asig_smooth_delay asig_smooth_delay;

/**
 * @brief Artifact free sweepable recursive delay.
 *
 * SmoothDelay implements a delay line that does not produce clicks or pitch shifting when the delay time
 * is changing.
 *
 * Public processor state; update configuration through the documented setters.
 */
struct asig_smooth_delay
{
    asig_object base; /**< Owned output, stream, fixed processing configuration and arithmetic state. */
    const asig_stream *input; /**< Borrowed input with at least base.bufsize samples. */
    double delay; /**< Stored scalar delay in seconds, initially 0.25. */
    double feedback; /**< Stored scalar feedback, initially zero. */
    const asig_stream *delay_stream; /**< Borrowed audio delay control in seconds, or NULL for scalar mode. */
    const asig_stream *feedback_stream; /**< Borrowed per-sample feedback control, or NULL for scalar mode. */
    asig_sample crossfade; /**< Sample-precision crossfade time in seconds. */
    asig_sample max_delay; /**< Sample-precision fixed maximum delay in seconds. */
    asig_sample one_over_sr; /**< Sample-precision one-sample minimum delay in seconds. */
    asig_sample amp1; /**< First tap's current gain, initially zero. */
    asig_sample amp2; /**< Second tap's current gain, initially one. */
    asig_sample inc1; /**< First tap's per-sample gain increment. */
    asig_sample inc2; /**< Second tap's per-sample gain increment. */
    int current; /**< Most recently selected tap index, initially one. */
    long timer; /**< Samples elapsed in the current transition interval. */
    long size; /**< Positive ring length: truncate(max_delay * base.sr + 0.5). */
    long in_count; /**< Next ring write index, less than size. */
    long sampdel; /**< Rounded delay interval controlling the next tap update. */
    asig_sample sampdel1; /**< First tap delay in samples; initially one_over_sr. */
    asig_sample sampdel2; /**< Second tap delay in samples; initially one_over_sr. */
    asig_sample *buffer; /**< Owned ring of size samples plus one interpolation guard sample. */
    void (*kernel)(asig_smooth_delay *self); /**< Cached scalar/audio delay and feedback callback. */
};

/**
 * @brief Allocate cleared output and ring storage, and initialize inactive, unregistered processing.
 * @param self Uninitialized storage; destroy before reinitializing. Failure leaves it safe to destroy.
 * @param sample_rate Finite positive sampling rate in Hz with a finite positive sample-precision reciprocal.
 * Adding the ring length to the negative initial tap position must advance in sample precision.
 * @param frames Positive processing block size in samples.
 * @param input Borrowed initialized input with at least frames samples; keep alive while connected.
 * @param crossfade Crossfade time in seconds, narrowed to sample precision; its rounded sample count must
 * fit long. Nonpositive finite counts use a one-sample fade. The default Python value is 0.05 seconds.
 * @param max_delay Finite positive maximum delay in seconds, narrowed to sample precision; its rounded
 * sample count must be positive, fit long, and allow allocation of the ring and guard sample.
 * @param allocator Copied callbacks or NULL for defaults; its context must outlive this processor.
 * @retval ASIG_OK Initialized with delay 0.25 seconds, feedback zero, multiplier 1 and offset zero.
 * @retval ASIG_INVALID_ARGUMENT Invalid storage, configuration, input, allocator or index dimensions.
 * @retval ASIG_OUT_OF_MEMORY An allocation failed; all partially allocated storage was released.
 */
asig_status asig_smooth_delay_init(
    asig_smooth_delay *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    double crossfade,
    double max_delay,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot a server's effective processing configuration without registering the stream.
 * @param self Uninitialized storage, safe to destroy on failure; destroy before reinitializing.
 * @param server Initialized server; subsequent configuration changes do not reconfigure this processor.
 * @param input Borrowed input with at least the effective block size in samples; keep alive while connected.
 * @param crossfade Finite sample-representable crossfade in seconds, with a representable rounded sample count.
 * @param max_delay Finite positive sample-representable maximum delay in seconds with valid ring dimensions.
 * @param allocator Copied allocator or NULL for defaults; its context must outlive this processor.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY, as for the explicit initializer.
 */
asig_status asig_smooth_delay_init_from_server(
    asig_smooth_delay *self,
    const asig_server *server,
    const asig_stream *input,
    double crossfade,
    double max_delay,
    const asig_allocator *allocator
);

/**
 * @brief Unregister, free output and ring storage, and clear state; repeated destruction is safe.
 * @param self Initialized, zero-initialized or failed-initialization storage, or NULL.
 * Disconnect consumers before destruction. Borrowed input/control sources remain owned by the caller.
 */
void asig_smooth_delay_destroy(asig_smooth_delay *self);

/**
 * @brief Replace the input while preserving ring storage, tap positions, gains and transition timing.
 * @param self Initialized processor.
 * @param input Borrowed initialized stream with at least base.bufsize samples, nonoverlapping with output.
 * Keep its descriptor and samples alive while connected.
 * @return ASIG_OK on success; ASIG_INVALID_ARGUMENT preserves the previous connection.
 */
asig_status asig_smooth_delay_set_input(asig_smooth_delay *self, const asig_stream *input);

/**
 * @brief Set scalar delay and disconnect its audio control without restarting a transition.
 * @param self Initialized processor.
 * @param value Delay in seconds. NaN is rejected; infinities use the normal endpoint clamping.
 * Processing narrows to sample precision, then checks the one-sample minimum followed by the maximum.
 * New delay values are adopted only when timer reaches zero.
 * @return ASIG_OK on success; ASIG_INVALID_ARGUMENT preserves scalar, source and mode.
 */
asig_status asig_smooth_delay_set_delay(asig_smooth_delay *self, double value);

/**
 * @brief Select a borrowed audio delay control, preserving the stored scalar and transition state.
 * @param self Initialized processor.
 * @param source Initialized stream of at least base.bufsize samples in seconds, or NULL for scalar mode.
 * Keep its descriptor and samples alive while connected; the buffer must not overlap this processor's output.
 * Samples are read only when timer is zero. NaN uses the one-sample minimum; other values use the normal
 * minimum-then-maximum branch order. Infinities clamp to their corresponding endpoints.
 * @return ASIG_OK on success; ASIG_INVALID_ARGUMENT preserves the previous source and mode.
 */
asig_status asig_smooth_delay_set_delay_stream(asig_smooth_delay *self, const asig_stream *source);

/**
 * @brief Set scalar feedback and disconnect its audio control, preserving delay and transition history.
 * @param self Initialized processor.
 * @param value Feedback normally in [0, 1]; processing clamps finite out-of-range values and infinities.
 * NaN follows the feedback equations without recovery.
 * @return ASIG_OK on success; ASIG_INVALID_ARGUMENT for invalid storage preserves the existing state.
 */
asig_status asig_smooth_delay_set_feedback(asig_smooth_delay *self, double value);

/**
 * @brief Select per-sample feedback without changing the stored scalar or processor history.
 * @param self Initialized processor.
 * @param source Initialized stream of at least base.bufsize samples, or NULL to restore scalar mode.
 * Keep its descriptor and samples alive while connected; its buffer must not overlap this processor's output.
 * Samples use the scalar setter's clamping and nonfinite behavior.
 * @return ASIG_OK on success; ASIG_INVALID_ARGUMENT preserves the previous source and mode.
 */
asig_status asig_smooth_delay_set_feedback_stream(asig_smooth_delay *self, const asig_stream *source);

/**
 * @brief Set the fade time used by subsequent tap transitions without restarting the current one.
 * @param self Initialized processor.
 * @param value Finite crossfade time in seconds, narrowed to sample precision; its rounded sample count
 * must fit long. At transition start, the count is limited to the delay interval, then raised to at least 1.
 * @return ASIG_OK on success; ASIG_INVALID_ARGUMENT preserves the previous crossfade value.
 */
asig_status asig_smooth_delay_set_crossfade(asig_smooth_delay *self, double value);

/**
 * @brief Clear all ring samples, including the interpolation guard, without changing other state.
 * @param self Initialized processor, or NULL. Current output, write position, tap gains and timer are preserved.
 */
void asig_smooth_delay_reset(asig_smooth_delay *self);

/**
 * @brief Generate one complete output block, update ring and transition state, and apply arithmetic.
 * @param self Initialized processor with live input/control buffers of at least base.bufsize samples.
 * Processing allocates no memory and ignores stream activity. Output and stream are base.data and base.stream,
 * valid until destruction. Delay adoption is interval-based; feedback is applied to every written sample.
 */
void asig_smooth_delay_process(asig_smooth_delay *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_SMOOTH_DELAY_H
