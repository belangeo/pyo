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

/** @file fast_sine.h
 * @brief FastSine numerical processing and persistent state.
 */
#ifndef ASIG_FAST_SINE_H
#define ASIG_FAST_SINE_H

#include "object.h"
#include "server.h"
#include "table.h"
#include "interpolation.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief A fast sine wave approximation using the formula of a parabola.
 *
 * This object implements two sin approximations that are even faster than a linearly interpolated table
 * lookup. With `quality` set to 1, the approximation is more accurate but also more expensive on the CPU
 * (still cheaper than a Sine object). With `quality` = 0, the algorithm gives a worse approximation of
 * the sin function but it is very fast (and well suitable for generating LFO).
 *
 * Initialize before use, keep storage stable and serialize all access. Borrowed owners outlive connections.
 * Stop/play retains numerical history unless the host explicitly resets it; initialization is unregistered.
 * Uses a parabolic sine approximation, with an optional correction at quality 1. Frequency is not
 * clipped; the phase performs only one positive wrap per sample. Negative frequency can move phase
 * below -pi and produce unbounded output. Reset restores the clipped initial phase, retaining output.
 *
 * Owned FastSine with borrowed providers.
 */
typedef struct asig_fast_sine
{
    asig_object base; /**< Owned output, arithmetic, scheduling and configuration snapshot. */
    void (*process)(struct asig_fast_sine *self); /**< Cached generation kernel. */
    double freq; /**< Frequency in Hz; scalar default 1000. */
    const asig_stream *freq_stream; /**< Optional borrowed audio control block. */
    asig_sample initphase; /**< Clipped reset phase in cycles. */
    int quality; /**< Sine approximation quality, zero or one. */
    asig_sample pointer_pos; /**< Retained phase in radians. */
    asig_sample two_pi_on_sr; /**< Sample-precision radians per Hz increment. */
    asig_sample b; /**< Parabolic sine linear coefficient. */
    asig_sample c; /**< Parabolic sine quadratic coefficient. */
} asig_fast_sine;

/**
 * @brief Initialize an inactive, unregistered FastSine with default controls and initial history.
 * @param self Uninitialized or destroyed stable storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocations must fit size_t.
 * @param initphase Initial phase in cycles; finite values clip to [0,1] in sample precision and NaN propagates. Reset restores this phase.
 * @param quality Approximation quality; initialization clips integers to 0 or 1.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_fast_sine_init(
    asig_fast_sine *self,
    double sample_rate,
    int frames,
    asig_sample initphase,
    int quality,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from effective server configuration without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; subsequent configuration changes do not reconfigure self.
 * @param initphase Initial phase in cycles; finite values clip to [0,1] in sample precision and NaN propagates. Reset restores this phase.
 * @param quality Approximation quality; initialization clips integers to 0 or 1.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_fast_sine_init_from_server(
    asig_fast_sine *self,
    const asig_server *server,
    asig_sample initphase,
    int quality,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation or host calls.
 * @param self Initialized object with live providers; serialize edits and processing. Applies configured arithmetic after generation.
 */
void asig_fast_sine_process(asig_fast_sine *self);

/**
 * @brief Unregister and release storage; consumers must disconnect first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_fast_sine_destroy(asig_fast_sine *self);

/**
 * @brief Set frequency in hz as a scalar or per-sample block.
 * @param self Initialized object.
 * @param value Frequency in Hz; used only for NULL source and converted to sample precision by the selected kernel.
 * @param source Optional borrowed stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, source and dispatch.
 */
asig_status asig_fast_sine_set_freq(asig_fast_sine *self, double value, const asig_stream *source);

/**
 * @brief Change quality without resetting numerical history.
 * @param self Initialized object.
 * @param value Approximation quality; initialization clips integers to 0 or 1. Setter accepts only 0 or 1.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves settings and dispatch.
 */
asig_status asig_fast_sine_set_quality(asig_fast_sine *self, int value);

/**
 * @brief Reset the oscillator position; other history and scheduling remain unchanged.
 * @param self Initialized object.
 */
void asig_fast_sine_reset(asig_fast_sine *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_FAST_SINE_H
