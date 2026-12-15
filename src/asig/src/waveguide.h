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

/**
 * @file waveguide.h
 * @brief Feedback waveguide resonator with lowpass, fractional-delay, and DC-blocking filters.
 */
#ifndef ASIG_WAVEGUIDE_H
#define ASIG_WAVEGUIDE_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Forward declaration of the waveguide resonator. */
typedef struct asig_waveguide asig_waveguide;

/**
 * @brief Basic waveguide model.
 *
 * This waveguide model consisting of one delay-line with a simple lowpass filtering and lagrange
 * interpolation.
 *
 * Do not move initialized objects. Hosts serialize processing, edits, and destruction. Keep connected
 * stream owners alive until disconnection. Use the common base API for output arithmetic and scheduling.
 *
 * Owned waveguide delay/filter state with borrowed input and control streams.
 */
struct asig_waveguide
{
    asig_object base; /**< Owned output, scheduling, arithmetic, and fixed processing configuration. */
    const asig_stream *input; /**< Borrowed input of at least base.bufsize samples. */
    double freq; /**< Retained scalar resonance frequency in Hz; default 100. */
    double dur; /**< Retained scalar decay time in seconds; default 0.99. */
    const asig_stream *freq_stream; /**< Borrowed per-sample frequency control, or NULL for scalar mode. */
    const asig_stream *dur_stream; /**< Borrowed per-sample decay control, or NULL for scalar mode. */
    asig_sample min_freq; /**< Fixed minimum frequency in Hz, narrowed at initialization. */
    asig_sample nyquist; /**< Upper frequency clamp, sample-precision rate multiplied by 0.45. */
    asig_sample last_freq; /**< Most recently used clamped frequency in Hz. */
    asig_sample last_samp_del; /**< Cached fractional delay length in samples. */
    asig_sample last_dur; /**< Most recently used positive decay time in seconds. */
    asig_sample last_feed; /**< Cached feedback attenuation. */
    long size; /**< Fixed delay ring length in samples, no greater than INT_MAX. */
    int in_count; /**< Current write position in the delay ring. */
    asig_sample lpsamp; /**< Lowpass delay history. */
    asig_sample coeffs[5]; /**< Fourth-order Lagrange fractional-delay coefficients. */
    asig_sample lagrange[4]; /**< Lagrange filter input history. */
    asig_sample xn1; /**< DC-blocking filter input delay. */
    asig_sample yn1; /**< DC-blocking filter output delay. */
    asig_sample *buffer; /**< Owned ring with size + 1 allocated samples, including an endpoint copy. */
    void (*kernel)(asig_waveguide *self); /**< Cached scalar/audio frequency and decay dispatch. */
};

/**
 * @brief Initialize an inactive, unregistered resonator with zero output and delay/filter history.
 *
 * Defaults to frequency 100 Hz, decay 0.99 s, multiplier 1, and offset 0. Scalars narrow to sample precision
 * during processing. Frequencies clamp first to min_freq when lower, otherwise to 0.45 times the narrowed
 * sample rate when at or above that boundary. Nonpositive decay times process as 0.1 s. Feedback reaches
 * one percent after the configured decay time under constant controls.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive processing block length in samples.
 * @param input Borrowed initialized readable stream of at least frames samples; keep its owner alive.
 * @param min_freq Minimum frequency in Hz; commonly 20. Must remain finite and positive after sample
 *     narrowing and produce a nonempty rounded ring and safely representable delay indices.
 * @param allocator Callbacks to copy, or NULL for standard allocation; context must outlive the object.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_waveguide_init(
    asig_waveguide *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    double min_freq,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from a snapshot of effective server configuration without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server whose effective rate and block length are copied.
 * @param input Borrowed initialized stream matching the effective block length, kept alive while connected.
 * @param min_freq Minimum frequency in Hz, with the explicit initializer's size and indexing constraints.
 * @param allocator Callbacks to copy, or NULL for standard allocation.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_waveguide_init_from_server(
    asig_waveguide *self,
    const asig_server *server,
    const asig_stream *input,
    double min_freq,
    const asig_allocator *allocator
);

/**
 * @brief Generate a complete resonator block and apply common arithmetic without allocating.
 *
 * Audio controls vary per sample. NaN frequency samples emit zero before arithmetic and retain all
 * resonator state for that sample. Duration controls retain C floating-point behavior, including NaNs.
 * In scalar-frequency/audio-decay mode, feedback is recomputed only when decay changes; frequency changes
 * update delay coefficients while retaining cached feedback until such a decay change.
 * @param self Initialized resonator with live borrowed input and controls; direct calls ignore activity.
 */
void asig_waveguide_process(asig_waveguide *self);

/**
 * @brief Clear delay, fractional-filter, lowpass, and DC-blocking histories without resetting position.
 * @param self Initialized resonator, or NULL; preserves parameters, cached coefficients/feedback, current
 *     output, scheduling, and ring write position.
 */
void asig_waveguide_reset(asig_waveguide *self);

/**
 * @brief Unregister and free owned output and delay storage; consumers must disconnect first.
 * @param self Initialized, zero-initialized, or failed-initialization state; NULL is accepted.
 */
void asig_waveguide_destroy(asig_waveguide *self);

/**
 * @brief Replace the borrowed input without clearing delay/filter history.
 * @param self Initialized resonator.
 * @param input Initialized readable stream of at least base.bufsize samples, kept alive while connected;
 *     storage must not overlap output storage.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid connections preserve state.
 */
asig_status asig_waveguide_set_input(asig_waveguide *self, const asig_stream *input);

/**
 * @brief Set scalar frequency and disconnect its audio control without clearing history.
 * @param self Initialized resonator.
 * @param value Frequency in Hz; narrows to sample precision during processing and follows the documented
 *     frequency clamps. NaN is rejected; either infinity follows the corresponding clamp.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid values preserve control and dispatch.
 */
asig_status asig_waveguide_set_freq(asig_waveguide *self, double value);

/**
 * @brief Connect per-sample resonance frequencies without clearing history.
 * @param self Initialized resonator.
 * @param source Borrowed initialized stream of at least base.bufsize samples, kept alive while connected;
 *     storage must not overlap the output. NULL restores the retained scalar. NaN samples hold state and
 *     emit zero before output arithmetic; finite samples and infinities follow the frequency clamps.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid streams preserve control and dispatch.
 */
asig_status asig_waveguide_set_freq_stream(asig_waveguide *self, const asig_stream *source);

/**
 * @brief Set scalar decay time and disconnect its audio control without clearing history.
 * @param self Initialized resonator.
 * @param value Decay time in seconds, narrowed to sample precision during processing. Nonpositive values
 *     process as 0.1 s; other values, including nonfinite values, retain C floating-point semantics.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT for NULL self; failure preserves state.
 */
asig_status asig_waveguide_set_dur(asig_waveguide *self, double value);

/**
 * @brief Connect per-sample decay times without clearing history.
 * @param self Initialized resonator.
 * @param source Borrowed initialized stream of at least base.bufsize samples, kept alive while connected;
 *     storage must not overlap the output. NULL restores the retained scalar. Nonpositive samples process
 *     as 0.1 s; nonfinite samples retain C floating-point semantics.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid streams preserve control and dispatch.
 */
asig_status asig_waveguide_set_dur_stream(asig_waveguide *self, const asig_stream *source);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_WAVEGUIDE_H
