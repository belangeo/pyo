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

/** @file matrix_rec_loop.h
 * @brief Continuous matrix recording with independent wrap-trigger progress.
 */
#ifndef ASIG_MATRIX_REC_LOOP_H
#define ASIG_MATRIX_REC_LOOP_H

#include "matrix.h"
#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief MatrixRecLoop records samples in loop into a previously created NewMatrix.
 *
 * See asig_new_matrix to create an empty matrix.
 *
 * MatrixRecLoop records samples into the matrix, row after row, until the matrix is full and then loop
 * back to the beginning.
 *
 * Keep initialized storage stable and serialize processing, source edits and destruction. Matrix/input owners
 * outlive their connections, and the recorder outlives trigger views. Matrix recording cursor and trigger
 * progress are distinct. Triggers occur every width*height+1 recorded samples. Stop/play retains progress;
 * live replacement/resize changes the trigger boundary without resetting the shared matrix cursor.
 *
 * Owned looping recorder borrowing a writable matrix and an audio input.
 */
typedef struct
{
    asig_object base; /**< Owned scheduling, configuration and silent output block. */
    asig_matrix *matrix; /**< Borrowed writable live matrix descriptor. */
    const asig_stream *input; /**< Borrowed readable audio block. */
    size_t pointer; /**< Independent trigger progress, retained across stop/play and matrix replacement. */
    asig_sample *triggers; /**< Owned per-sample wrap-trigger block. */
    asig_sample *scratch; /**< Owned input snapshot, preserving aliasing with destination storage. */
    asig_stream trigger_stream; /**< Stable raw trigger descriptor; do not register separately. */
} asig_matrix_rec_loop;

/**
 * @brief Initialize an inactive, unregistered looping recorder with zero trigger progress.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocation products must fit size_t.
 * @param matrix Borrowed valid writable matrix; owner outlives connection. Shared cursor is retained.
 * @param input Borrowed readable stream with at least frames samples; provider outlives connection.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_matrix_rec_loop_init(
    asig_matrix_rec_loop *self,
    double sample_rate,
    int frames,
    asig_matrix *matrix,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registering a stream.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; subsequent configuration changes do not reconfigure self.
 * @param matrix Borrowed valid writable matrix; owner outlives connection.
 * @param input Borrowed readable stream with at least the effective block length; provider outlives connection.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_matrix_rec_loop_init_from_server(
    asig_matrix_rec_loop *self,
    const asig_server *server,
    asig_matrix *matrix,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot and record one full input block, updating triggers without allocation or host callbacks.
 * @param self Initialized recorder with live providers; serialize access with all edits.
 */
void asig_matrix_rec_loop_process(asig_matrix_rec_loop *self);

/**
 * @brief Replace the destination while retaining independent trigger progress and scheduling.
 * @param self Initialized recorder.
 * @param matrix Borrowed valid writable matrix; owner outlives connection. Its shared cursor is retained.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_matrix_rec_loop_set_matrix(asig_matrix_rec_loop *self, asig_matrix *matrix);

/**
 * @brief Replace the input without resetting recording or trigger progress.
 * @param self Initialized recorder.
 * @param input Borrowed readable stream with at least base.bufsize samples; provider outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_matrix_rec_loop_set_input(asig_matrix_rec_loop *self, const asig_stream *input);

/**
 * @brief Unregister and free owned blocks; disconnect trigger consumers first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_matrix_rec_loop_destroy(asig_matrix_rec_loop *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_MATRIX_REC_LOOP_H
