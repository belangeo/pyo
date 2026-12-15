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
 * @file disto.h
 * @brief Rational waveshaping distortion with a recursive lowpass filter.
 */
#ifndef ASIG_DISTO_H
#define ASIG_DISTO_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Forward declaration of the distortion processor. */
typedef struct asig_disto asig_disto;

/**
 * @brief Kind of Arc tangent distortion.
 *
 * Apply a kind of arc tangent distortion with controllable drive, followed by a one pole lowpass filter,
 * to the input signal.
 *
 * Uses a rational waveshaper formula followed by lowpass filtering.
 *
 * The waveshaper algorithm is:
 *
 * @code{.unparsed}
 * y[n] = (1 + k) * x[n] / (1 + k * abs(x[n]))
 * @endcode
 *
 * where:
 *
 * @code{.unparsed}
 * k = (2 * drive) / (1 - drive)
 * @endcode
 *
 * Do not copy or move initialized objects. Hosts serialize processing, edits, and destruction.
 * Keep connected stream owners alive until disconnection. Use the common base API for output arithmetic
 * and scheduling; processing performs no allocation.
 *
 * Owned distortion state with borrowed input and drive/slope controls.
 */
struct asig_disto
{
    asig_object base; /**< Owned output, stream, arithmetic, and fixed processing configuration. */
    const asig_stream *input; /**< Borrowed input of at least base.bufsize readable samples. */
    double drive; /**< Retained scalar distortion amount; default 0.75. */
    double slope; /**< Retained scalar lowpass smoothing amount; default 0.5. */
    const asig_stream *drive_stream; /**< Borrowed per-sample drive control; NULL selects scalar mode. */
    const asig_stream *slope_stream; /**< Borrowed per-sample slope control; NULL selects scalar mode. */
    asig_sample y1; /**< Recursive lowpass history, before output arithmetic. */
    void (*kernel)(asig_disto *self); /**< Cached dispatch for the four scalar/audio control combinations. */
};

/**
 * @brief Initialize an inactive, unregistered distortion processor with zero output and filter history.
 *
 * Defaults are drive 0.75, slope 0.5, multiplier 1, and offset 0. Scalars retain double precision until
 * processing narrows them to sample precision. Drive processes in [0, 0.998] and slope in [0, 0.999];
 * clamping applies after narrowing. Audio controls vary per sample. NaNs retain C floating-point semantics
 * and may propagate into the recursive history; either infinity follows the respective control clamp.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples.
 * @param input Borrowed initialized readable stream of at least frames samples; keep its owner alive.
 * @param allocator Callbacks to copy, or NULL for standard allocation; context must outlive the object.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_disto_init(
    asig_disto *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from a snapshot of effective server configuration without registering.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server whose effective rate and block length are copied.
 * @param input Borrowed initialized readable stream matching the effective block length.
 * @param allocator Callbacks to copy, or NULL for standard allocation.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_disto_init_from_server(
    asig_disto *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Generate one complete distortion block and apply output arithmetic without allocating.
 * @param self Initialized processor with live borrowed input/controls; direct calls ignore activity.
 */
void asig_disto_process(asig_disto *self);

/**
 * @brief Unregister and free owned output; consumers must disconnect first.
 * @param self Initialized, zero-initialized, or failed-initialization state; NULL is accepted.
 */
void asig_disto_destroy(asig_disto *self);

/**
 * @brief Replace the borrowed input while retaining recursive filter history.
 * @param self Initialized processor.
 * @param input Initialized readable stream of at least base.bufsize samples, kept alive while connected;
 *     storage must not overlap the output.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid connections preserve state.
 */
asig_status asig_disto_set_input(asig_disto *self, const asig_stream *input);

/**
 * @brief Set scalar drive and disconnect its audio source without clearing filter history.
 * @param self Initialized processor.
 * @param value Control value; processing narrows it to sample precision and clamps it to [0, .998].
 *     NaNs retain C floating-point semantics and infinities follow the clamp.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT for NULL self; failure preserves state.
 */
asig_status asig_disto_set_drive(asig_disto *self, double value);

/**
 * @brief Connect per-sample drive controls without clearing filter history.
 * @param self Initialized processor.
 * @param source Borrowed initialized readable stream of at least base.bufsize samples, kept alive while
 *     connected; storage must not overlap the output. NULL restores the retained scalar. Samples process
 *     with the scalar setter's clamping and nonfinite behavior.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid streams preserve the control and dispatch.
 */
asig_status asig_disto_set_drive_stream(asig_disto *self, const asig_stream *source);

/**
 * @brief Set scalar slope and disconnect its audio source without clearing filter history.
 * @param self Initialized processor.
 * @param value Control value; processing narrows it to sample precision and clamps it to [0, .999].
 *     NaNs retain C floating-point semantics and infinities follow the clamp.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT for NULL self; failure preserves state.
 */
asig_status asig_disto_set_slope(asig_disto *self, double value);

/**
 * @brief Connect per-sample slope controls without clearing filter history.
 * @param self Initialized processor.
 * @param source Borrowed initialized readable stream of at least base.bufsize samples, kept alive while
 *     connected; storage must not overlap the output. NULL restores the retained scalar. Samples process
 *     with the scalar setter's clamping and nonfinite behavior.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid streams preserve the control and dispatch.
 */
asig_status asig_disto_set_slope_stream(asig_disto *self, const asig_stream *source);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_DISTO_H
