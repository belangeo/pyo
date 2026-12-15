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

/** @file sig_to.h
 * @brief Native SigTo signal generation with scheduling and arithmetic.
 */
#ifndef ASIG_SIG_TO_H
#define ASIG_SIG_TO_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Convert a numeric value to an audio signal with portamento.
 *
 * When the target value changes, a linear ramp is applied from the current value to the new value. This
 * can smooth changes in an audio signal's control parameters.
 *
 * Keep initialized storage stationary and serialize all access. Native initialization is inactive and
 * unregistered and snapshots rate/block length. Borrowed control providers outlive connections.
 * Processing allocates no native storage. Stop/play and control edits retain numerical history.
 * Scalar values convert to sample precision at generation; nonfinite values propagate as signals.
 * A target change samples duration and starts a linear ramp, advancing before output and landing
 * exactly on its final sample. Duration edits alone retain the active ramp. Scalar targets sample
 * audio duration at index zero; audio targets sample duration at the changed sample. Nonpositive or
 * invalid live durations select an immediate transition. Initial output is raw initial, without arithmetic.
 *
 * SigTo with owned output and native numerical state.
 */
typedef struct
{
    asig_object base; /**< Owned output, configuration, scheduling, allocator and arithmetic. */
    double value; /**< Scalar target before sample conversion; nonfinite targets propagate. */
    const asig_stream *value_stream; /**< Borrowed optional per-sample targets. */
    double time; /**< Scalar ramp time in seconds, sampled only on target changes. */
    const asig_stream *time_stream; /**< Borrowed ramp time, sampled at the matching target sample. */
    asig_sample last_value; /**< Most recently observed target. */
    asig_sample current_value; /**< Current unscaled ramp value. */
    int64_t time_step; /**< Truncated ramp length in samples; nonpositive means immediate. */
    asig_sample step_val; /**< Per-sample increment prepared at a target change. */
    int64_t time_count; /**< Completed ramp samples; retained across stop/play. */
} asig_sig_to;

/**
 * @brief Generate a complete output block and apply configured arithmetic.
 * @param self Initialized stationary object, with all borrowed providers kept alive; serialize access.
 */
void asig_sig_to_process(asig_sig_to *self);

/**
 * @brief Allocate inactive/unregistered output and initialize default controls/history.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy; do not reinitialize live storage.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocation products must fit size_t.
 * @param initial Initial raw output/current value, converted to sample precision; nonfinite values propagate.
 * @param allocator Callbacks to copy, or NULL for defaults; context remains host-owned and outlives self.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure preserves prior settings and connections.
 */
asig_status asig_sig_to_init(
    asig_sig_to *self,
    double sample_rate,
    int frames,
    double initial,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from effective server configuration without registering.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy; do not reinitialize live storage.
 * @param server Initialized server whose effective rate/block length are copied; NULL fails.
 * @param initial Initial raw output/current value, converted to sample precision; nonfinite values propagate.
 * @param allocator Callbacks to copy, or NULL for defaults; context remains host-owned and outlives self.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure preserves prior settings and connections.
 */
asig_status asig_sig_to_init_from_server(
    asig_sig_to *self,
    const asig_server *server,
    double initial,
    const asig_allocator *allocator
);

/**
 * @brief Change the value connection or scalar without rendering or resetting history.
 * @param self Initialized stationary object, with all borrowed providers kept alive; serialize access.
 * @param value Scalar signal value; NaN/infinity and sample overflow propagate rather than being clipped.
 * @param source Optional borrowed per-sample control with at least base.bufsize readable samples; NULL selects the scalar.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves prior settings and connections.
 */
asig_status asig_sig_to_set_value(asig_sig_to *self, double value, const asig_stream *source);

/**
 * @brief Change duration without resetting history immediately; positive time is measured in seconds.
 * @param self Initialized stationary object, with all borrowed providers kept alive; serialize access.
 * @param value Finite duration in seconds at sample precision, with sample counts fitting signed 64-bit. Nonpositive means immediate.
 * @param source Optional borrowed per-sample control with at least base.bufsize readable samples; NULL selects the scalar.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves prior settings and connections.
 */
asig_status asig_sig_to_set_time(asig_sig_to *self, double value, const asig_stream *source);

/**
 * @brief Unregister, release owned output and clear state; borrowed providers are unchanged.
 * @param self Initialized, zeroed or destroyed storage, or NULL; disconnect consumers before destruction.
 */
void asig_sig_to_destroy(asig_sig_to *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_SIG_TO_H
