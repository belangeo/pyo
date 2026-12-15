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

/** @file multi_band.h
 * @brief Two to sixteen phase-aligned Linkwitz-Riley crossover bands.
 */
#ifndef ASIG_MULTI_BAND_H
#define ASIG_MULTI_BAND_H

#include "multi_output.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Splits an input signal into multiple frequency bands.
 *
 * The input signal will be separated into `num` logarithmically spaced frequency bands using
 * fourth-order Linkwitz-Riley lowpass and highpass filters. Each band will then be assigned to an
 * independent audio stream. The sum of all bands reproduces the same signal as the `input`. Useful for
 * multiband processing.
 *
 * User-defined frequencies can be assigned with asig_multi_band_set_frequencies().
 *
 * Keep initialized objects at stable addresses and serialize all access. Raw outputs have no arithmetic;
 * connect asig_output views for independently scheduled output arithmetic. Histories are double precision.
 *
 * Owned multi-band crossover state with a borrowed audio input.
 */
typedef struct
{
    asig_multi_output base; /**< @brief Owned scheduling and stable, band-major raw outputs. */
    const asig_stream *input; /**< @brief Borrowed readable input; must outlive the connection. */
    int nbands; /**< @brief Fixed band count, clamped to [2, 16] at initialization. */
    double x1[240]; /**< @brief Input histories for the splitter/allpass stages. */
    double x2[240]; /**< @brief Input histories for the splitter/allpass stages. */
    double x3[240]; /**< @brief Input histories for the splitter/allpass stages. */
    double x4[240]; /**< @brief Input histories for the splitter/allpass stages. */
    double y1[240]; /**< @brief Output histories for the splitter/allpass stages. */
    double y2[240]; /**< @brief Output histories for the splitter/allpass stages. */
    double y3[240]; /**< @brief Output histories for the splitter/allpass stages. */
    double y4[240]; /**< @brief Output histories for the splitter/allpass stages. */
    double b1[15]; /**< @brief Common denominator coefficients. */
    double b2[15]; /**< @brief Common denominator coefficients. */
    double b3[15]; /**< @brief Common denominator coefficients. */
    double b4[15]; /**< @brief Common denominator coefficients. */
    double la0[15]; /**< @brief Lowpass numerator coefficients. */
    double la1[15]; /**< @brief Lowpass numerator coefficients. */
    double la2[15]; /**< @brief Lowpass numerator coefficients. */
    double ha0[15]; /**< @brief Highpass numerator coefficients. */
    double ha1[15]; /**< @brief Highpass numerator coefficients. */
    double ha2[15]; /**< @brief Highpass numerator coefficients. */
    double frequencies[15]; /**< @brief Configured crossover frequencies in Hz, in supplied order. */
    asig_sample *scratch; /**< @brief Owned workspace containing four blocks of base.bufsize samples. */
} asig_multi_band;

/** @brief Initialize an inactive, unregistered crossover with zeroed histories and output buffers.
 * Defaults are pow((i+1)/bands, 3)*14950+50 Hz for each boundary, evaluated in double precision.
 * No Nyquist clamping or sorting is performed. Destroy before reinitializing; disconnect consumers first.
 * @param self Fresh or destroyed storage. Failure leaves storage safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz yielding finite default coefficients.
 * @param frames Positive block size in samples; allocation products must fit size_t.
 * @param input Borrowed readable input providing at least frames samples; keep its storage alive.
 * @param bands Requested band count; values below 2 select 2 and values above 16 select 16.
 * @param allocator Copied callbacks, or NULL for defaults; allocator context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid configuration, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_multi_band_init(
    asig_multi_band *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int bands,
    const asig_allocator *allocator
);

/** @brief Initialize using a snapshot of effective server configuration without registration.
 * Defaults, ownership and failure behavior match the explicit initializer.
 * @param self Fresh or destroyed storage.
 * @param server Initialized server with valid effective configuration; no ownership is taken.
 * @param input Borrowed readable stream providing at least the effective block size in samples.
 * @param bands Requested band count, clamped to [2, 16].
 * @param allocator Copied callbacks, or NULL for defaults; context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_multi_band_init_from_server(
    asig_multi_band *self,
    const asig_server *server,
    const asig_stream *input,
    int bands,
    const asig_allocator *allocator
);

/** @brief Unregister the producer, free owned buffers and clear state; repeated calls are safe.
 * @param self Initialized, zeroed or failed-initialization storage; NULL is allowed. Disconnect users first.
 */
void asig_multi_band_destroy(asig_multi_band *self);

/** @brief Replace the borrowed input without resetting crossover histories or output buffers.
 * @param self Initialized crossover.
 * @param input Readable stream with at least base.bufsize samples, disjoint from all owned sample buffers.
 * Keep its descriptor and storage alive until replacement or destruction.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT for invalid/aliased input with the previous connection preserved.
 */
asig_status asig_multi_band_set_input(asig_multi_band *self, const asig_stream *input);

/** @brief Atomically replace all boundary coefficients without clearing filter histories.
 * Copies values and prepares coefficients on the stack without allocating. Values remain in supplied order;
 * duplicates, descending values and finite values outside the Nyquist range are not sorted or clamped.
 * Frequencies that yield nonfinite coefficients are rejected with all previous state preserved.
 * @param self Initialized crossover.
 * @param frequencies Array of finite double-precision cutoff frequencies in Hz; borrowed only for this call.
 * @param count Must equal nbands-1. The array must contain at least count readable values.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure does not change coefficients or histories.
 */
asig_status asig_multi_band_set_frequencies(asig_multi_band *self, const double *frequencies, size_t count);

/** @brief Compute every raw band once without allocation or output arithmetic.
 * Runs regardless of scheduling activity and writes exactly base.bufsize samples to every output descriptor.
 * @param self Initialized crossover with live borrowed input. Serialize calls with setters and destruction.
 */
void asig_multi_band_process(asig_multi_band *self);

/** @brief Get a stable raw output descriptor without processing or consuming samples.
 * @param self Initialized crossover, or NULL.
 * @param band Zero-based band index, less than nbands.
 * @return Borrowed descriptor, or NULL for invalid storage/index. Keep the producer alive until all users
 * disconnect. Samples are overwritten on the next producer block and are unaffected by view arithmetic.
 */
const asig_stream *asig_multi_band_get_output(const asig_multi_band *self, size_t band);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_MULTI_BAND_H
