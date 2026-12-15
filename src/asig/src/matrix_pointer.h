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
 * @file matrix_pointer.h
 * @brief Audio-rate bilinear matrix reading.
 */
#ifndef ASIG_MATRIX_POINTER_H
#define ASIG_MATRIX_POINTER_H

#include "matrix.h"
#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Matrix reader with control on the 2D pointer position.
 *
 * Owned reader state with borrowed matrix and coordinate streams; do not copy or move.
 */
typedef struct
{
    asig_object base; /**< Owned output, scheduling, and arithmetic state. */
    const asig_matrix *matrix; /**< Borrowed stable matrix descriptor. */
    const asig_stream *x; /**< Borrowed horizontal normalized position stream. */
    const asig_stream *y; /**< Borrowed vertical normalized position stream. */
} asig_matrix_pointer;

/**
 * @brief Initialize an inactive reader; all connections must outlive the reader or be replaced.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive sample rate in Hz.
 * @param frames Positive block length in samples.
 * @param matrix Borrowed readable initialized matrix with guard storage.
 * @param x Borrowed stream with at least frames normalized horizontal positions.
 * @param y Borrowed stream with at least frames normalized vertical positions.
 * @param allocator Callbacks to copy, or NULL for standard allocation.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_matrix_pointer_init(
    asig_matrix_pointer *self,
    double sample_rate,
    int frames,
    const asig_matrix *matrix,
    const asig_stream *x,
    const asig_stream *y,
    const asig_allocator *allocator
);

/**
 * @brief Initialize with the server's effective configuration without registering the stream.
 * @param self Uninitialized or destroyed storage.
 * @param server Initialized server; rate and block size are snapshotted.
 * @param matrix Borrowed initialized readable matrix.
 * @param x Borrowed horizontal coordinate stream matching the effective block size.
 * @param y Borrowed vertical coordinate stream matching the effective block size.
 * @param allocator Callbacks to copy, or NULL for standard allocation.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_matrix_pointer_init_from_server(
    asig_matrix_pointer *self,
    const asig_server *server,
    const asig_matrix *matrix,
    const asig_stream *x,
    const asig_stream *y,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release owned output; all source connections remain borrowed.
 * @param self Initialized, destroyed, or zero-initialized reader; NULL is accepted.
 */
void asig_matrix_pointer_destroy(asig_matrix_pointer *self);

/**
 * @brief Read a complete block, then apply cached native output arithmetic without allocating.
 * @param self Initialized reader; hosts serialize edits and keep its sources and matrix alive.
 */
void asig_matrix_pointer_process(asig_matrix_pointer *self);

/**
 * @brief Replace the matrix connection without changing coordinates or arithmetic.
 * @param self Initialized reader.
 * @param matrix Borrowed initialized readable descriptor that outlives its connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous connection.
 */
asig_status asig_matrix_pointer_set_matrix(asig_matrix_pointer *self, const asig_matrix *matrix);

/**
 * @brief Replace the horizontal coordinate connection.
 * @param self Initialized reader.
 * @param source Borrowed stream with at least base.bufsize samples that outlives its connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous connection.
 */
asig_status asig_matrix_pointer_set_x(asig_matrix_pointer *self, const asig_stream *source);

/**
 * @brief Replace the vertical coordinate connection.
 * @param self Initialized reader.
 * @param source Borrowed stream with at least base.bufsize samples that outlives its connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous connection.
 */
asig_status asig_matrix_pointer_set_y(asig_matrix_pointer *self, const asig_stream *source);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_MATRIX_POINTER_H
