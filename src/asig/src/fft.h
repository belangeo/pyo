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
 * @file fft.h
 * @brief Windowed real Fourier analysis with three serialized output streams.
 */
#ifndef ASIG_FFT_H
#define ASIG_FFT_H

#include "multi_output.h"
#include "fft_kernel.h"
#include "window.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Raw serialized Fourier component names. */
typedef enum
{
    ASIG_FFT_REAL = 0, /**< Real bins from zero through the Nyquist bin. */
    ASIG_FFT_IMAG = 1, /**< Imaginary bins; DC is zero. Nyquist retains the previous slot value. */
    ASIG_FFT_BIN = 2 /**< Bin indices in sample precision, not Hz. */
} asig_fft_output;

/**
 * @brief Fast Fourier Transform.
 *
 * FFT analyses an input signal and converts it into the spectral domain. Three audio signals are sent
 * out of the object, the `real` part, from bin 0 (DC) to bin size/2 (Nyquist), the `imaginary` part,
 * from bin 0 to bin size/2-1, and the bin number, an increasing count from 0 to size-1. `real` and
 * `imaginary` buffer's left samples up to size-1 are filled with zeros. Use asig_fft_get_output() to
 * retrieve the signal components.
 *
 * Do not copy or move after initialization. Hosts serialize edits and processing. Transform size
 * changes preserve descriptor addresses and reset frame buffers/counters. No processing allocation occurs.
 *
 * Owned single-phase analysis state with borrowed inputs.
 */
typedef struct
{
    asig_multi_output base; /**< Owned scheduling and raw component output state. */
    const asig_stream *input; /**< Borrowed time-domain audio input. */
    int size; /**< Supported transform length in samples. */
    int hsize; /**< Nyquist index, size / 2. */
    int hopsize; /**< Initial phase offset in samples, zero through size - 1. */
    int incount; /**< Current serialized position; negative during initial phase delay. */
    asig_window_type window_type; /**< Window type; unrecognized values use Hann. */
    asig_sample *storage; /**< Owned contiguous workspace allocation. */
    asig_sample *inframe; /**< Writable input transform frame. */
    asig_sample *outframe; /**< Transformed frame used by the following cycle. */
    asig_sample *window; /**< Prepared analysis/synthesis window. */
    asig_sample *twiddle[4]; /**< Prepared split-radix trigonometric rows within storage. */
} asig_fft;

/**
 * @brief Initialize an inactive transform without registering its stream.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive processing block length in samples, independent of transform size.
 * @param input Borrowed initialized stream of at least frames samples; owner must outlive connection.
 * @param size Supported power-of-two transform length accepted by asig_fft_size_is_valid().
 * @param hopsize Initial serialized phase delay, nonnegative and less than size.
 * @param window_type Window shape, using the named numeric values and Hann fallback.
 * @param allocator Callbacks to copy, or NULL for standard allocation; may point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_fft_init(
    asig_fft *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int size,
    int hopsize,
    asig_window_type window_type,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from effective server configuration without registration.
 * @param self Uninitialized or destroyed storage.
 * @param server Initialized server; its effective rate/block size are snapshotted.
 * @param input Borrowed initialized stream of at least the effective block length; owner must outlive connection.
 * @param size Supported transform length in samples.
 * @param hopsize Initial phase delay in samples, nonnegative and less than size.
 * @param window_type Window shape; unrecognized values use Hann.
 * @param allocator Callbacks to copy, or NULL for standard allocation.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_fft_init_from_server(
    asig_fft *self,
    const asig_server *server,
    const asig_stream *input,
    int size,
    int hopsize,
    asig_window_type window_type,
    const asig_allocator *allocator
);

/**
 * @brief Process one complete block without allocation, retaining skipped startup slots.
 * @param self Initialized transform with live connections. Updates real, imaginary, and bin sources once.
 */
void asig_fft_process(asig_fft *self);

/**
 * @brief Prepare a complete replacement workspace and commit its size/phase atomically.
 * @param self Initialized transform.
 * @param size Supported transform length in samples.
 * @param hopsize Nonnegative phase delay, less than size.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY. Failure preserves all state;
 *     success zeroes transform frames and component blocks, resets incount to -hopsize, and retains descriptors.
 */
asig_status asig_fft_set_size(asig_fft *self, int size, int hopsize);

/**
 * @brief Regenerate the current window without resetting frames or phase position.
 * @param self Initialized transform.
 * @param window_type Window shape; unrecognized values use Hann.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the selected window.
 */
asig_status asig_fft_set_window(asig_fft *self, asig_window_type window_type);

/**
 * @brief Replace borrowed input connections without resetting frames or position.
 * @param self Initialized transform.
 * @param input Borrowed initialized stream of at least base.bufsize samples; owner must outlive connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves existing connections.
 */
asig_status asig_fft_set_inputs(asig_fft *self, const asig_stream *input);

/**
 * @brief Get a named raw analysis output without running the producer.
 * @param self Initialized producer, or NULL.
 * @param output Named component selector.
 * @return Borrowed descriptor, or NULL for an invalid producer/selector. Descriptor addresses survive
 *     transform-size changes; keep the producer alive until all consumers disconnect.
 */
const asig_stream *asig_fft_get_output(const asig_fft *self, asig_fft_output output);

/**
 * @brief Unregister and free owned transform/output storage; borrowers must disconnect first.
 * @param self Initialized, zero-initialized, or destroyed object; NULL is accepted.
 */
void asig_fft_destroy(asig_fft *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_FFT_H
