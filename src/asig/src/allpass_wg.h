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

/** @file allpass_wg.h
 * @brief Detuned waveguide with three allpass delays and a DC blocker.
 */
#ifndef ASIG_ALLPASS_WG_H
#define ASIG_ALLPASS_WG_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Out of tune waveguide model with a recursive allpass network.
 *
 * This waveguide model consisting of one delay-line with a 3-stages recursive allpass filter which made
 * the resonances of the waveguide out of tune.
 *
 * Keep initialized objects at stable addresses. Serialize all processing, mutation and destruction.
 * Scalars retain double precision until the selected processing kernel narrows them to sample precision.
 *
 * Owned waveguide state and borrowed audio/control streams.
 */
typedef struct asig_allpass_wg
{
    asig_object base; /**< @brief Owned output, arithmetic and scheduling state. */
    const asig_stream *input; /**< @brief Borrowed readable audio input. */
    double freq; /**< @brief Stored scalar waveguide frequency in Hz, initially 100. */
    double feed; /**< @brief Stored scalar feedback, initially zero; processing scales and clamps it. */
    double detune; /**< @brief Stored scalar detune amount, initially 0.5. */
    const asig_stream *freq_stream; /**< @brief Borrowed per-sample frequency source, or NULL for scalar mode. */
    const asig_stream *feed_stream; /**< @brief Borrowed per-sample feedback source, or NULL for scalar mode. */
    const asig_stream *detune_stream; /**< @brief Borrowed per-sample detune source, or NULL for scalar mode. */
    asig_sample min_freq; /**< @brief Fixed minimum frequency in Hz, narrowed during initialization. */
    asig_sample nyquist; /**< @brief Upper frequency limit, (asig_sample)base.sr * 0.45. */
    long size; /**< @brief Main delay length in samples, rounded from base.sr / min_freq. */
    int allpass_size; /**< @brief Allpass delay length in samples, truncated from base.sr * 0.0025. */
    int in_count; /**< @brief Main delay write position in samples. */
    int allpass_in_count[3]; /**< @brief Per-allpass write positions in samples. */
    asig_sample *allpass_buffer[3]; /**< @brief Owned allpass rings, each with two padding samples. */
    asig_sample xn1; /**< @brief Previous DC-blocker input sample. */
    asig_sample yn1; /**< @brief Previous DC-blocker output sample. */
    asig_sample *buffer; /**< @brief Owned main delay ring with two padding samples. */
    void (*kernel)(struct asig_allpass_wg *self); /**< @brief Cached kernel selected by control setters. */
} asig_allpass_wg;

/** @brief Initialize inactive, unregistered state with zeroed output and delay histories.
 * Defaults are frequency 100 Hz, feedback 0, detune 0.5, multiplier 1 and additive offset 0.
 * Allocates the main delay and three allpass delays. Destroy before reinitializing this storage.
 * @param self Fresh or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive rate in Hz yielding nonempty, representable main/allpass rings.
 * @param frames Positive block size in samples; allocation products must fit size_t.
 * @param input Borrowed audio stream with at least frames readable samples; keep alive while connected.
 * @param min_freq Finite positive minimum frequency in Hz, narrowed to sample precision before sizing.
 * The rounded main ring must fit int because the write position is int.
 * @param allocator Copied callbacks, or NULL for defaults; its context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid configuration, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_allpass_wg_init(
    asig_allpass_wg *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    double min_freq,
    const asig_allocator *allocator
);

/** @brief Initialize from a snapshot of effective server configuration without registration.
 * Defaults, lifetime rules and failure behavior match the explicit initializer.
 * @param self Fresh or destroyed storage.
 * @param server Initialized server with valid effective configuration; borrowed only for this call.
 * @param input Borrowed readable stream with at least the effective block size in samples.
 * @param min_freq Finite positive minimum frequency in Hz, narrowed before delay sizing.
 * @param allocator Copied callbacks, or NULL for defaults; context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_allpass_wg_init_from_server(
    asig_allpass_wg *self,
    const asig_server *server,
    const asig_stream *input,
    double min_freq,
    const asig_allocator *allocator
);

/** @brief Unregister, release all owned sample buffers and zero state; repeated calls are safe.
 * @param self Initialized, zeroed or failed-initialization storage; NULL is accepted. Disconnect users first.
 */
void asig_allpass_wg_destroy(asig_allpass_wg *self);

/** @brief Clear all delay histories and DC-blocker state and reset all write positions to zero.
 * Preserves current output samples, controls, arithmetic and scheduling.
 * @param self Initialized waveguide, or NULL.
 */
void asig_allpass_wg_reset(asig_allpass_wg *self);

/** @brief Replace borrowed audio input without resetting delay histories or scheduling.
 * @param self Initialized waveguide.
 * @param input Readable stream with at least base.bufsize samples disjoint from all owned sample buffers.
 * Keep its descriptor and sample storage alive until replacement or destruction.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous connection.
 */
asig_status asig_allpass_wg_set_input(asig_allpass_wg *self, const asig_stream *input);

/** @brief Set a scalar freq, disconnecting its audio source without resetting histories.
 * Frequency is clamped to min_freq and nyquist in the documented branch order.
 * @param self Initialized waveguide.
 * @param value Scalar frequency in Hz; IEEE values are retained until processing.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT if self is not initialized.
 */
asig_status asig_allpass_wg_set_freq(asig_allpass_wg *self, double value);

/** @brief Select a borrowed per-sample freq source without resetting histories.
 * @param self Initialized waveguide.
 * @param source Readable stream with at least base.bufsize samples disjoint from owned sample buffers,
 * or NULL to restore the retained scalar. Keep its descriptor and sample storage alive while connected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous source and mode.
 */
asig_status asig_allpass_wg_set_freq_stream(asig_allpass_wg *self, const asig_stream *source);

/** @brief Set a scalar feed, disconnecting its audio source without resetting histories.
 * Processing scales feedback by 0.4525 and clamps the result to [0, 0.4525].
 * @param self Initialized waveguide.
 * @param value Scalar dimensionless feedback; IEEE values are retained until processing.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT if self is not initialized.
 */
asig_status asig_allpass_wg_set_feed(asig_allpass_wg *self, double value);

/** @brief Select a borrowed per-sample feed source without resetting histories.
 * @param self Initialized waveguide.
 * @param source Readable stream with at least base.bufsize samples disjoint from owned sample buffers,
 * or NULL to restore the retained scalar. Keep its descriptor and sample storage alive while connected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous source and mode.
 */
asig_status asig_allpass_wg_set_feed_stream(asig_allpass_wg *self, const asig_stream *source);

/** @brief Set a scalar detune, disconnecting its audio source without resetting histories.
 * The raw value shifts pitch before the allpass-delay detune is clamped to [0.05, 1].
 * @param self Initialized waveguide.
 * @param value Scalar dimensionless detune; IEEE values are retained until processing.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT if self is not initialized.
 */
asig_status asig_allpass_wg_set_detune(asig_allpass_wg *self, double value);

/** @brief Select a borrowed per-sample detune source without resetting histories.
 * @param self Initialized waveguide.
 * @param source Readable stream with at least base.bufsize samples disjoint from owned sample buffers,
 * or NULL to restore the retained scalar. Keep its descriptor and sample storage alive while connected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous source and mode.
 */
asig_status asig_allpass_wg_set_detune_stream(asig_allpass_wg *self, const asig_stream *source);

/** @brief Generate one full block with the selected processing kernel and shared output arithmetic.
 * Allocates no memory and runs regardless of scheduling activity. Invalid, nonfinite or unrepresentable
 * computed delay indices produce zero for that sample and preserve delay/DC history until a valid sample.
 * Other IEEE arithmetic, control clamp order and interpolation rounding retain floating-point behavior.
 * @param self Initialized waveguide with every borrowed input/control still alive. Serialize all access.
 */
void asig_allpass_wg_process(asig_allpass_wg *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_ALLPASS_WG_H
