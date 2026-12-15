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
 * @file four_band.h
 * @brief Four-band phase-aligned Linkwitz-Riley crossover producer.
 */
#ifndef ASIG_FOUR_BAND_H
#define ASIG_FOUR_BAND_H

#include "multi_output.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Forward declaration of the four-band producer. */
typedef struct asig_four_band asig_four_band;

/**
 * @brief Splits an input signal into four frequency bands.
 *
 * The input signal will be separated into 4 bands around `freqs` arguments using fourth-order
 * Linkwitz-Riley lowpass and highpass filters. Each band will then be assigned to an independent audio
 * stream. The sum of the four bands reproduces the same signal as the `input`. Useful for multiband
 * processing.
 *
 * Do not move initialized objects. Register only base.stream; component descriptors are raw readable
 * outputs for asig_output views. Hosts serialize processing, edits, and destruction. Connected stream
 * owners must remain alive until disconnection; all processing workspace is prepared at initialization.
 *
 * Owned four-output crossover with borrowed input and block-rate frequency controls.
 */
struct asig_four_band
{
    asig_multi_output base; /**< Owned scheduling, configuration, and four stable band descriptors. */
    const asig_stream *input; /**< Borrowed input of at least base.bufsize readable samples. */
    double freq1; /**< Retained scalar crossover frequency in Hz; default 150. */
    const asig_stream *freq1_stream; /**< Borrowed block-rate control; NULL selects the scalar. */
    double last_freq1; /**< Last frequency used to prepare crossover 1 coefficients, in Hz. */
    double freq2; /**< Retained scalar crossover frequency in Hz; default 500. */
    const asig_stream *freq2_stream; /**< Borrowed block-rate control; NULL selects the scalar. */
    double last_freq2; /**< Last frequency used to prepare crossover 2 coefficients, in Hz. */
    double freq3; /**< Retained scalar crossover frequency in Hz; default 2000. */
    const asig_stream *freq3_stream; /**< Borrowed block-rate control; NULL selects the scalar. */
    double last_freq3; /**< Last frequency used to prepare crossover 3 coefficients, in Hz. */
    double x1[12]; /**< Delay history for the twelve lowpass and highpass filter sections. */
    double x2[12]; /**< Delay history for the twelve lowpass and highpass filter sections. */
    double x3[12]; /**< Delay history for the twelve lowpass and highpass filter sections. */
    double x4[12]; /**< Delay history for the twelve lowpass and highpass filter sections. */
    double y1[12]; /**< Recursive output history for the twelve filter sections. */
    double y2[12]; /**< Recursive output history for the twelve filter sections. */
    double y3[12]; /**< Recursive output history for the twelve filter sections. */
    double y4[12]; /**< Recursive output history for the twelve filter sections. */
    double b1[3]; /**< Recursive denominator coefficients for the three crossovers. */
    double b2[3]; /**< Recursive denominator coefficients for the three crossovers. */
    double b3[3]; /**< Recursive denominator coefficients for the three crossovers. */
    double b4[3]; /**< Recursive denominator coefficients for the three crossovers. */
    double la0[3]; /**< Lowpass numerator coefficients for the three crossovers. */
    double la1[3]; /**< Lowpass numerator coefficients for the three crossovers. */
    double la2[3]; /**< Lowpass numerator coefficients for the three crossovers. */
    double ha0[3]; /**< Highpass numerator coefficients for the three crossovers. */
    double ha1[3]; /**< Highpass numerator coefficients for the three crossovers. */
    double ha2[3]; /**< Highpass numerator coefficients for the three crossovers. */
    asig_sample *scratch; /**< Owned four-block workspace for splitting and phase alignment. */
    void (*kernel)(asig_four_band *self); /**< Cached dispatch for the eight scalar/audio control modes. */
};

/**
 * @brief Initialize an inactive, unregistered four-band producer with zero filter history and outputs.
 *
 * Defaults to crossovers at 150, 500, and 2000 Hz. Scalars retain double precision; connected controls
 * use only sample zero of each processing block. Frequencies are used without clamping or reordering.
 * Each crossover is fourth order; lower bands receive phase alignment from subsequent crossovers.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples.
 * @param input Borrowed initialized readable stream of at least frames samples; keep its owner alive.
 * @param allocator Callbacks to copy, or NULL for standard allocation; context must outlive the object.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_four_band_init(
    asig_four_band *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from a snapshot of effective server configuration without registering.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server whose effective rate and block length are copied.
 * @param input Borrowed initialized stream matching the effective block length, kept alive while connected.
 * @param allocator Callbacks to copy, or NULL for standard allocation.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_four_band_init_from_server(
    asig_four_band *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Generate all four bands once without allocation or output arithmetic.
 * @param self Initialized producer with live borrowed sources; direct calls ignore scheduling activity.
 */
void asig_four_band_process(asig_four_band *self);

/**
 * @brief Get a raw band descriptor without advancing the producer.
 * @param self Initialized producer, or NULL.
 * @param band Band index, zero for the lowest through three for the highest frequency band.
 * @return Borrowed descriptor stable until destruction, or NULL for invalid storage or index. Keep the
 *     producer alive while connected; the next processing call overwrites the component block.
 */
const asig_stream *asig_four_band_get_output(const asig_four_band *self, size_t band);

/**
 * @brief Replace the input connection without clearing filter history or component blocks.
 * @param self Initialized producer.
 * @param input Borrowed initialized stream of at least base.bufsize samples; storage must not overlap outputs.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid connections preserve existing state.
 */
asig_status asig_four_band_set_input(asig_four_band *self, const asig_stream *input);

/**
 * @brief Unregister and free all owned storage; component consumers must disconnect first.
 * @param self Initialized, zero-initialized, or failed-initialization state; NULL is accepted.
 */
void asig_four_band_destroy(asig_four_band *self);

/**
 * @brief Set scalar crossover 1 and disconnect its audio control, retaining filter history.
 * @param self Initialized producer.
 * @param value Frequency in Hz, used without clamping or ordering; singular or nonfinite values may
 *     yield nonfinite coefficients and output. New coefficients are prepared on the next processing call.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT for NULL self; failure preserves state.
 */
asig_status asig_four_band_set_freq1(asig_four_band *self, double value);

/**
 * @brief Control crossover 1 using sample zero of each block, retaining filter history.
 * @param self Initialized producer.
 * @param source Borrowed initialized readable stream of at least base.bufsize samples; storage must not
 *     overlap outputs. Keep its owner alive while connected. NULL restores the retained scalar frequency.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid streams preserve the previous control and dispatch.
 */
asig_status asig_four_band_set_freq1_stream(asig_four_band *self, const asig_stream *source);

/**
 * @brief Set scalar crossover 2 and disconnect its audio control, retaining filter history.
 * @param self Initialized producer.
 * @param value Frequency in Hz, used without clamping or ordering; singular or nonfinite values may
 *     yield nonfinite coefficients and output. New coefficients are prepared on the next processing call.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT for NULL self; failure preserves state.
 */
asig_status asig_four_band_set_freq2(asig_four_band *self, double value);

/**
 * @brief Control crossover 2 using sample zero of each block, retaining filter history.
 * @param self Initialized producer.
 * @param source Borrowed initialized readable stream of at least base.bufsize samples; storage must not
 *     overlap outputs. Keep its owner alive while connected. NULL restores the retained scalar frequency.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid streams preserve the previous control and dispatch.
 */
asig_status asig_four_band_set_freq2_stream(asig_four_band *self, const asig_stream *source);

/**
 * @brief Set scalar crossover 3 and disconnect its audio control, retaining filter history.
 * @param self Initialized producer.
 * @param value Frequency in Hz, used without clamping or ordering; singular or nonfinite values may
 *     yield nonfinite coefficients and output. New coefficients are prepared on the next processing call.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT for NULL self; failure preserves state.
 */
asig_status asig_four_band_set_freq3(asig_four_band *self, double value);

/**
 * @brief Control crossover 3 using sample zero of each block, retaining filter history.
 * @param self Initialized producer.
 * @param source Borrowed initialized readable stream of at least base.bufsize samples; storage must not
 *     overlap outputs. Keep its owner alive while connected. NULL restores the retained scalar frequency.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid streams preserve the previous control and dispatch.
 */
asig_status asig_four_band_set_freq3_stream(asig_four_band *self, const asig_stream *source);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_FOUR_BAND_H
