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

/** @file sig.h
 * @brief Native Sig signal generation with scheduling and arithmetic.
 */
#ifndef ASIG_SIG_H
#define ASIG_SIG_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Convert a numeric value to an audio signal.
 *
 * Keep initialized storage stationary and serialize all access. Native initialization is inactive and
 * unregistered and snapshots rate/block length. Borrowed control providers outlive connections.
 * Processing allocates no native storage. Stop/play and control edits retain numerical history.
 * Scalar values convert to sample precision at generation; nonfinite values propagate as signals.
 * Init output is zero; setters do not render. Call process to refresh a constant or copied input block.
 *
 * Sig with owned output and native numerical state.
 */
typedef struct
{
    asig_object base; /**< Owned output, configuration, scheduling, allocator and arithmetic. */
    double value; /**< Scalar value before sample conversion; nonfinite values propagate. */
    const asig_stream *value_stream; /**< Borrowed optional per-sample values. */
} asig_sig;

/**
 * @brief Generate a complete output block and apply configured arithmetic.
 * @param self Initialized stationary object, with all borrowed providers kept alive; serialize access.
 */
void asig_sig_process(asig_sig *self);

/**
 * @brief Allocate inactive/unregistered output and initialize default controls/history.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy; do not reinitialize live storage.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocation products must fit size_t.
 * @param allocator Callbacks to copy, or NULL for defaults; context remains host-owned and outlives self.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure preserves prior settings and connections.
 */
asig_status asig_sig_init(asig_sig *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Initialize from effective server configuration without registering.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy; do not reinitialize live storage.
 * @param server Initialized server whose effective rate/block length are copied; NULL fails.
 * @param allocator Callbacks to copy, or NULL for defaults; context remains host-owned and outlives self.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure preserves prior settings and connections.
 */
asig_status asig_sig_init_from_server(asig_sig *self, const asig_server *server, const asig_allocator *allocator);

/**
 * @brief Change the value connection or scalar without rendering or resetting history.
 * @param self Initialized stationary object, with all borrowed providers kept alive; serialize access.
 * @param value Scalar signal value; NaN/infinity and sample overflow propagate rather than being clipped.
 * @param source Optional borrowed per-sample control with at least base.bufsize readable samples; NULL selects the scalar.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves prior settings and connections.
 */
asig_status asig_sig_set_value(asig_sig *self, double value, const asig_stream *source);

/**
 * @brief Unregister, release owned output and clear state; borrowed providers are unchanged.
 * @param self Initialized, zeroed or destroyed storage, or NULL; disconnect consumers before destruction.
 */
void asig_sig_destroy(asig_sig *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_SIG_H
