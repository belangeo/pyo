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
 * @file ifft_matrix.h
 * @brief Inverse Fourier synthesis from a guarded matrix and serialized position/phase streams.
 */
#ifndef ASIG_IFFT_MATRIX_H
#define ASIG_IFFT_MATRIX_H

#include "object.h"
#include "matrix.h"
#include "fft_kernel.h"
#include "window.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Inverse Fast Fourier Transform with a matrix as input.
 *
 * IFFTMatrix takes a matrix as input and read it as it is a sonogram. On the current column, given by
 * the `index` argument, the cells at the bottom represent the lower frequencies of the spectrum and the
 * cells at the top, the higher frequencies of the spectrum.
 *
 * Because a matrix is usually used to store bipolar signals (with the amplitude between -1 and 1), a
 * cell value of -1 represent a frequency bin with no amplitude and a cell value of 1 represents the
 * maximum amplitude for the given frequency bin.
 *
 * The instantaneous angle value (in polar coordinates) of each frequency bin is given by the current
 * sample in the audio signal given to the `phase` argument. Generally speaking, the more noisy this
 * signal is, the more energy a bin with a positive amplitude value will have.
 *
 * Do not copy or move after initialization. Hosts serialize edits and processing. Transform size
 * changes preserve descriptor addresses and reset frame buffers/counters. No processing allocation occurs.
 *
 * Owned single-phase synthesis state with borrowed inputs.
 */
typedef struct
{
    asig_object base; /**< Owned scheduling and audio/arithmetic output state. */
    const asig_matrix *matrix; /**< Borrowed guarded matrix, kept alive while connected. */
    const asig_stream *index; /**< Borrowed normalized horizontal position input. */
    const asig_stream *phase; /**< Borrowed phase input in units of pi radians. */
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
} asig_ifft_matrix;

/**
 * @brief Initialize an inactive transform without registering its stream.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive processing block length in samples, independent of transform size.
 * @param matrix Borrowed initialized guarded matrix; owner outlives connection.
 * @param index Normalized horizontal position; borrowed initialized stream of at least frames samples; owner must outlive connection.
 * @param phase Phase in units of pi radians; borrowed initialized stream of at least frames samples; owner must outlive connection.
 * @param size Supported power-of-two transform length accepted by asig_fft_size_is_valid().
 * @param hopsize Initial serialized phase delay, nonnegative and less than size.
 * @param window_type Window shape, using the named numeric values and Hann fallback.
 * @param allocator Callbacks to copy, or NULL for standard allocation; may point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_ifft_matrix_init(
    asig_ifft_matrix *self,
    double sample_rate,
    int frames,
    const asig_matrix *matrix,
    const asig_stream *index,
    const asig_stream *phase,
    int size,
    int hopsize,
    asig_window_type window_type,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from effective server configuration without registration.
 * @param self Uninitialized or destroyed storage.
 * @param server Initialized server; its effective rate/block size are snapshotted.
 * @param matrix Borrowed initialized guarded matrix; owner outlives connection.
 * @param index Normalized horizontal position; borrowed initialized stream of at least the effective block length; owner must outlive connection.
 * @param phase Phase in units of pi radians; borrowed initialized stream of at least the effective block length; owner must outlive connection.
 * @param size Supported transform length in samples.
 * @param hopsize Initial phase delay in samples, nonnegative and less than size.
 * @param window_type Window shape; unrecognized values use Hann.
 * @param allocator Callbacks to copy, or NULL for standard allocation.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_ifft_matrix_init_from_server(
    asig_ifft_matrix *self,
    const asig_server *server,
    const asig_matrix *matrix,
    const asig_stream *index,
    const asig_stream *phase,
    int size,
    int hopsize,
    asig_window_type window_type,
    const asig_allocator *allocator
);

/**
 * @brief Process one complete block without allocation, retaining skipped startup slots.
 * @param self Initialized transform with live connections. Applies cached output arithmetic after synthesis.
 */
void asig_ifft_matrix_process(asig_ifft_matrix *self);

/**
 * @brief Prepare a complete replacement workspace and commit its size/phase atomically.
 * @param self Initialized transform.
 * @param size Supported transform length in samples.
 * @param hopsize Nonnegative phase delay, less than size.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY. Failure preserves all state;
 *     success zeroes transform frames and resets incount, retaining connected descriptor addresses.
 */
asig_status asig_ifft_matrix_set_size(asig_ifft_matrix *self, int size, int hopsize);

/**
 * @brief Regenerate the current window without resetting frames or phase position.
 * @param self Initialized transform.
 * @param window_type Window shape; unrecognized values use Hann.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the selected window.
 */
asig_status asig_ifft_matrix_set_window(asig_ifft_matrix *self, asig_window_type window_type);

/**
 * @brief Replace borrowed input connections without resetting frames or position.
 * @param self Initialized transform.
 * @param matrix Borrowed initialized guarded matrix; owner outlives connection.
 * @param index Normalized horizontal position; borrowed initialized stream of at least base.bufsize samples; owner must outlive connection.
 * @param phase Phase in units of pi radians; borrowed initialized stream of at least base.bufsize samples; owner must outlive connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves existing connections.
 */
asig_status asig_ifft_matrix_set_inputs(
    asig_ifft_matrix *self,
    const asig_matrix *matrix,
    const asig_stream *index,
    const asig_stream *phase
);

/**
 * @brief Unregister and free owned transform/output storage; borrowers must disconnect first.
 * @param self Initialized, zero-initialized, or destroyed object; NULL is accepted.
 */
void asig_ifft_matrix_destroy(asig_ifft_matrix *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_IFFT_MATRIX_H
