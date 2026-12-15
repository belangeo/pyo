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

/** @file var_port.h
 * @brief Native VarPort signal generation with scheduling and arithmetic.
 */
#ifndef ASIG_VAR_PORT_H
#define ASIG_VAR_PORT_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Completion notification after generation and before current-block arithmetic.
 * @param object Borrowed callback owner; keep it and the active producer alive through callback return.
 * The callback may configure the producer/arithmetic for subsequent processing. Arithmetic changes affect
 * the current block. Do not destroy the active producer. Host callback work may allocate or block.
 */
typedef void (*asig_var_port_callback)(void *object);

/**
 * @brief Convert a numeric value to an audio signal with portamento.
 *
 * When the target value changes, a smoothed ramp is applied from the current value to the new value. An
 * optional completion callback is called at the end of the ramp.
 *
 * Keep initialized storage stationary and serialize all access. Native initialization is inactive and
 * unregistered and snapshots rate/block length. Borrowed control providers outlive connections.
 * Processing allocates no native storage. Stop/play and control edits retain numerical history.
 * Scalar controls convert to sample precision when edited; nonfinite target values propagate as signals.
 * A target or duration change restarts the ramp using a time_step+1 increment. Completion is tested
 * after a complete block and includes a 0.1 second grace period. The callback runs once before output
 * arithmetic and may reenter setters. Initial output is raw initial. Default time is .025 seconds,
 * with cached time_step/timeout initially zero until set_time computes them; this also permits an
 * initial completion on the first block. Native callbacks contain no Python dependency.
 *
 * VarPort with owned output and native numerical state.
 */
typedef struct
{
    asig_object base; /**< Owned output, configuration, scheduling, allocator and arithmetic. */
    asig_sample value; /**< Scalar target converted to sample precision by its setter. */
    asig_sample time; /**< Scalar duration in seconds at sample precision. */
    asig_sample last_time; /**< Duration used by the active or last ramp. */
    asig_sample last_value; /**< Target used by the active or last ramp. */
    asig_sample current_value; /**< Current unscaled portamento value. */
    int64_t time_step; /**< Cached truncated ramp length; zero until set_time is called. */
    int64_t timeout; /**< Cached duration plus 0.1 second grace period, in samples. */
    asig_sample step_val; /**< Ramp increment, divided by time_step+1 on restart. */
    int64_t time_count; /**< Samples counted while flag is set, saturating at INT64_MAX. */
    int flag; /**< Nonzero while ramp/completion timing is running. */
    asig_var_port_callback callback; /**< Optional completion callback, invoked before arithmetic. */
    void *object; /**< Borrowed callback owner, kept alive by the host through callback return. */
} asig_var_port;

/**
 * @brief Generate a complete output block and apply configured arithmetic.
 * @param self Initialized stationary object, with all borrowed providers kept alive; serialize access.
 */
void asig_var_port_process(asig_var_port *self);

/**
 * @brief Allocate inactive/unregistered output and initialize default controls/history.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy; do not reinitialize live storage.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocation products must fit size_t.
 * @param initial Initial raw output/current value, converted to sample precision; nonfinite values propagate.
 * @param allocator Callbacks to copy, or NULL for defaults; context remains host-owned and outlives self.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure preserves prior settings and connections.
 */
asig_status asig_var_port_init(
    asig_var_port *self,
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
asig_status asig_var_port_init_from_server(
    asig_var_port *self,
    const asig_server *server,
    double initial,
    const asig_allocator *allocator
);

/**
 * @brief Change the value connection or scalar without rendering or resetting history.
 * @param self Initialized stationary object, with all borrowed providers kept alive; serialize access.
 * @param value Scalar signal value; NaN/infinity and sample overflow propagate rather than being clipped.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves prior settings and connections.
 */
asig_status asig_var_port_set_value(asig_var_port *self, double value);

/**
 * @brief Change duration without resetting history immediately; positive time is measured in seconds.
 * @param self Initialized stationary object, with all borrowed providers kept alive; serialize access.
 * @param value Finite duration in seconds at sample precision, with sample counts fitting signed 64-bit. Nonpositive means immediate.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves prior settings and connections.
 */
asig_status asig_var_port_set_time(asig_var_port *self, double value);

/**
 * @brief Replace the completion callback/owner without resetting ramp state.
 * @param self Initialized stationary object, with all borrowed providers kept alive; serialize access.
 * @param callback Optional completion callback, or NULL to disable notification without changing ramp state.
 * @param object Borrowed callback owner; keep it alive while connected and through callback return.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves prior settings and connections.
 */
asig_status asig_var_port_set_callback(asig_var_port *self, asig_var_port_callback callback, void *object);

/**
 * @brief Unregister, release owned output and clear state; borrowed providers are unchanged.
 * @param self Initialized, zeroed or destroyed storage, or NULL; disconnect consumers before destruction.
 */
void asig_var_port_destroy(asig_var_port *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_VAR_PORT_H
