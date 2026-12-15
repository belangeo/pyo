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

/** @file gate.h
 * @brief Squared-level noise gating with prepared lookahead storage and gain-envelope output.
 */

#ifndef ASIG_GATE_H
#define ASIG_GATE_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Noise gate owning its output, stream and lookahead history.
 * Keep initialized storage at a stable address. Input and parameter streams are borrowed; keep them alive
 * while connected and serialize processing and mutation. Use the asig_object interface on base for output
 * arithmetic, routing and scheduling. Stop/play preserve filter and lookahead history.
 */
typedef struct asig_gate asig_gate;

/**
 * @brief Allows a signal to pass only when its amplitude is above a set threshold.
 *
 * A noise gate is used when the level of the signal is below the level of the noise floor. The threshold
 * is set above the level of the noise and so when there is no signal the gate is closed. A noise gate
 * does not remove noise from the signal. When the gate is open both the signal and the noise will pass
 * through.
 *
 * Public processor state; update parameters and connections through their setters.
 */
struct asig_gate
{
    asig_object base; /**< Owned output, scheduling stream, configuration and arithmetic state. */
    const asig_stream *input; /**< Borrowed input with at least base.bufsize samples. */
    double thresh; /**< Stored scalar threshold in dB, initially -70. */
    double risetime; /**< Stored scalar opening time in seconds, initially 0.01. */
    double falltime; /**< Stored scalar closing time in seconds, initially 0.05. */
    double lookahead; /**< Last assigned lookahead in milliseconds, initially zero. */
    const asig_stream *thresh_stream; /**< Borrowed per-sample threshold in dB, or NULL for scalar mode. */
    const asig_stream *risetime_stream; /**< Borrowed per-sample opening time in seconds, or NULL. */
    const asig_stream *falltime_stream; /**< Borrowed per-sample closing time in seconds, or NULL. */
    int output_amp; /**< Zero selects gated delayed audio; any nonzero value selects the gain envelope. */
    asig_sample lpfollow; /**< Squared-level follower history. */
    asig_sample lpfactor; /**< Fixed 20 Hz level-follower coefficient. */
    asig_sample gate; /**< Current opening/closing gain envelope. */
    asig_sample last_risetime; /**< Last sample-precision opening time used to prepare its coefficient. */
    asig_sample last_falltime; /**< Last sample-precision closing time used to prepare its coefficient. */
    asig_sample rise_factor; /**< Cached sample-precision opening coefficient. */
    asig_sample fall_factor; /**< Cached sample-precision closing coefficient. */
    long lh_delay; /**< Truncated lookahead in samples, between zero and lh_size inclusive. */
    long lh_size; /**< Positive ring length: truncate(0.025 * sample_rate + 0.5). */
    long lh_in_count; /**< Next ring write index, less than lh_size. */
    asig_sample *lh_buffer; /**< Owned zero-initialized ring storage with lh_size + 1 samples. */
    void (*kernel)(asig_gate *self); /**< Cached callback for the eight scalar/audio control combinations. */
};

/**
 * @brief Prepare an inactive, unregistered gate with cleared history and default controls.
 * @param self Uninitialized storage; destroy before reinitializing. Failure leaves it safe to destroy.
 * @param sample_rate Finite positive sampling rate in Hz whose rounded 25 ms ring length fits [1, INT_MAX].
 * @param frames Positive processing block size in samples.
 * @param input Borrowed initialized stream with at least frames samples; keep alive while connected.
 * @param allocator Copied callbacks or NULL for defaults; its context must outlive this processor.
 * @retval ASIG_OK Initialized at -70 dB threshold, 0.01 s rise, 0.05 s fall, zero lookahead, audio output,
 * multiplier 1 and offset 0. Zero lookahead reads the ring slot before writing, producing a full-ring delay.
 * @retval ASIG_INVALID_ARGUMENT Invalid storage, rate, frames, allocator, input or ring dimensions.
 * @retval ASIG_OUT_OF_MEMORY An allocation failed; owned storage was released.
 */
asig_status asig_gate_init(
    asig_gate *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Initialize using a snapshot of a server's effective rate and block size without registration.
 * @param self Uninitialized storage, safe to destroy on failure; destroy before reinitializing.
 * @param server Initialized server; later configuration changes do not reconfigure this processor.
 * @param input Borrowed input with at least the effective block size in samples; keep alive while connected.
 * @param allocator Copied allocator or NULL for defaults; its context must outlive this processor.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY, as for the explicit initializer.
 */
asig_status asig_gate_init_from_server(
    asig_gate *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Unregister, free output and lookahead storage, and clear state; repeated calls are safe.
 * @param self Initialized, zero-initialized or failed-initialization storage, or NULL.
 * Disconnect consumers first. Borrowed input/control sources remain owned by the caller.
 */
void asig_gate_destroy(asig_gate *self);

/**
 * @brief Replace the input while preserving gate and lookahead history.
 * @param self Initialized gate.
 * @param input Borrowed initialized stream with at least base.bufsize samples, nonoverlapping with output.
 * Keep its descriptor and data alive while connected.
 * @return ASIG_OK on success; ASIG_INVALID_ARGUMENT preserves the previous input.
 */
asig_status asig_gate_set_input(asig_gate *self, const asig_stream *input);

/**
 * @brief Set a scalar threshold and disconnect its audio control without clearing history.
 * @param self Initialized gate.
 * @param value Threshold in dB; all doubles, including infinity and NaN, are accepted.
 * The stored scalar is narrowed to sample precision during processing. Nonpositive rise/fall values use
 * 0.0001 seconds, except when all three controls are audio-rate, where they use 0.001 seconds.
 * @return ASIG_OK on success; ASIG_INVALID_ARGUMENT for invalid storage preserves the existing state.
 */
asig_status asig_gate_set_thresh(asig_gate *self, double value);

/**
 * @brief Select a borrowed audio threshold, retaining the stored scalar and all filter history.
 * @param self Initialized gate.
 * @param source Initialized stream of at least base.bufsize samples in dB, or NULL for scalar mode.
 * Keep its descriptor and data alive while connected; its buffer must not overlap this gate's output.
 * Nonfinite samples follow the filter equations. Rise/fall fallback times match the scalar setter contract.
 * @return ASIG_OK on success; ASIG_INVALID_ARGUMENT preserves the previous source and processing mode.
 */
asig_status asig_gate_set_thresh_stream(asig_gate *self, const asig_stream *source);

/**
 * @brief Set a scalar opening time and disconnect its audio control without clearing history.
 * @param self Initialized gate.
 * @param value Opening time in seconds; all doubles, including infinity and NaN, are accepted.
 * The stored scalar is narrowed to sample precision during processing. Nonpositive rise/fall values use
 * 0.0001 seconds, except when all three controls are audio-rate, where they use 0.001 seconds.
 * @return ASIG_OK on success; ASIG_INVALID_ARGUMENT for invalid storage preserves the existing state.
 */
asig_status asig_gate_set_risetime(asig_gate *self, double value);

/**
 * @brief Select a borrowed audio opening time, retaining the stored scalar and all filter history.
 * @param self Initialized gate.
 * @param source Initialized stream of at least base.bufsize samples in seconds, or NULL for scalar mode.
 * Keep its descriptor and data alive while connected; its buffer must not overlap this gate's output.
 * Nonfinite samples follow the filter equations. Rise/fall fallback times match the scalar setter contract.
 * @return ASIG_OK on success; ASIG_INVALID_ARGUMENT preserves the previous source and processing mode.
 */
asig_status asig_gate_set_risetime_stream(asig_gate *self, const asig_stream *source);

/**
 * @brief Set a scalar closing time and disconnect its audio control without clearing history.
 * @param self Initialized gate.
 * @param value Closing time in seconds; all doubles, including infinity and NaN, are accepted.
 * The stored scalar is narrowed to sample precision during processing. Nonpositive rise/fall values use
 * 0.0001 seconds, except when all three controls are audio-rate, where they use 0.001 seconds.
 * @return ASIG_OK on success; ASIG_INVALID_ARGUMENT for invalid storage preserves the existing state.
 */
asig_status asig_gate_set_falltime(asig_gate *self, double value);

/**
 * @brief Select a borrowed audio closing time, retaining the stored scalar and all filter history.
 * @param self Initialized gate.
 * @param source Initialized stream of at least base.bufsize samples in seconds, or NULL for scalar mode.
 * Keep its descriptor and data alive while connected; its buffer must not overlap this gate's output.
 * Nonfinite samples follow the filter equations. Rise/fall fallback times match the scalar setter contract.
 * @return ASIG_OK on success; ASIG_INVALID_ARGUMENT preserves the previous source and processing mode.
 */
asig_status asig_gate_set_falltime_stream(asig_gate *self, const asig_stream *source);

/**
 * @brief Set lookahead without clearing the ring or resetting its write position.
 * @param self Initialized gate.
 * @param milliseconds Finite lookahead narrowed to sample precision, then checked against [0, 25] ms
 * before the sample-delay conversion, which truncates toward zero. Zero delay reads before writing and retains full-ring latency.
 * @return ASIG_OK on success; ASIG_INVALID_ARGUMENT for invalid storage, range or unrepresentable ring
 * index leaves lookahead and current delay unchanged.
 */
asig_status asig_gate_set_lookahead(asig_gate *self, double milliseconds);

/**
 * @brief Select delayed gated audio or the gain envelope without resetting history.
 * @param self Initialized gate.
 * @param value Zero selects delayed gated audio; any nonzero integer selects the gain envelope.
 * Both outputs use the base object's configured arithmetic.
 * @return ASIG_OK on success; ASIG_INVALID_ARGUMENT for invalid storage preserves the selection.
 */
asig_status asig_gate_set_output_amp(asig_gate *self, int value);

/**
 * @brief Process a complete block, update gate and delay histories, and apply output arithmetic.
 * @param self Initialized gate with live, nonoverlapping input/control buffers of at least base.bufsize samples.
 * Processing allocates no memory and ignores stream activity. Compares smoothed input squared against
 * pow(10, threshold * 0.05), then applies opening/closing smoothing. Output and stream are base.data and
 * base.stream, valid until destruction. Nonfinite values follow the original equations without recovery.
 */
void asig_gate_process(asig_gate *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_GATE_H
