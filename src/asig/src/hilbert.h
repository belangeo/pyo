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

/** @file hilbert.h
 * @brief Two six-stage allpass branches producing Hilbert real and imaginary components.
 */
#ifndef ASIG_HILBERT_H
#define ASIG_HILBERT_H

#include "multi_output.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Hilbert transform.
 *
 * Hilbert is an IIR filter based implementation of a broad-band 90 degree phase difference network. The
 * outputs of hilbert have an identical frequency response to the input (i.e. they sound the same), but
 * the two outputs have a constant phase difference of 90 degrees, plus or minus some small amount of
 * error, throughout the entire frequency range. The outputs are in quadrature.
 *
 * Hilbert is useful in the implementation of many digital signal processing techniques that require a
 * signal in phase quadrature. The real part corresponds to the cosine output of hilbert, while the
 * imaginary part corresponds to the sine output. The two outputs have a constant phase difference
 * throughout the audio range that corresponds to the phase relationship between cosine and sine waves.
 *
 * Keep initialized storage at a stable address and serialize processing, edits and destruction.
 * Register only base.stream. Output 0 is real and output 1 is imaginary; use asig_output for independently
 * scheduled component views and arithmetic. Input owners must outlive their connections, and the producer
 * must outlive all component views. Stop/play retains filter memories and the most recent component block.
 *
 * Owned Hilbert producer with a borrowed audio input and two raw component streams.
 */
typedef struct asig_hilbert
{
    asig_multi_output base; /**< Owned producer scheduling and two component blocks. */
    const asig_stream *input; /**< Borrowed readable input of at least base.bufsize samples. */
    asig_sample coefs[12]; /**< Fixed allpass coefficients computed at initialization. */
    asig_sample x1[12]; /**< Previous input at each allpass stage. */
    asig_sample y1[12]; /**< Previous output at each allpass stage. */
} asig_hilbert;

/**
 * @brief Initialize an inactive, unregistered producer with silent filter memories and outputs.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz; all computed coefficients must be finite.
 * @param frames Positive block length in samples; allocation products must fit size_t.
 * @param input Borrowed readable stream of at least frames samples; its owner outlives the connection.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid dimensions/input or unrepresentable coefficients,
 *     or ASIG_OUT_OF_MEMORY. Outputs remain stable until destruction and are overwritten by processing.
 */
asig_status asig_hilbert_init(
    asig_hilbert *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from an effective server configuration snapshot without registering the stream.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; subsequent configuration changes do not reconfigure self.
 * @param input Borrowed readable stream of at least the effective block length; owner outlives connection.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_hilbert_init_from_server(
    asig_hilbert *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Update both component blocks once, without allocation or advancing component-view scheduling.
 * @param self Initialized producer with a live input; serialize processing and edits.
 */
void asig_hilbert_process(asig_hilbert *self);

/**
 * @brief Replace the borrowed input while retaining coefficients, filter memories and scheduling.
 * @param self Initialized producer.
 * @param input Borrowed readable stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current input.
 */
asig_status asig_hilbert_set_input(asig_hilbert *self, const asig_stream *input);

/**
 * @brief Unregister the producer and release its component storage; disconnect consumers first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_hilbert_destroy(asig_hilbert *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_HILBERT_H
