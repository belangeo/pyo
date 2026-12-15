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
 * @file matrix_rec.h
 * @brief One-shot row-major matrix recording with completion triggers.
 */
#ifndef ASIG_MATRIX_REC_H
#define ASIG_MATRIX_REC_H

#include "matrix.h"
#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief MatrixRec records samples into a previously created NewMatrix.
 *
 * See asig_new_matrix to create an empty matrix.
 *
 * The host starts recording through stream scheduling. Recording continues until the matrix is full.
 * Call asig_matrix_rec_reset() before starting again to overwrite previously recorded values. Stopping
 * the stream stops recording.
 *
 * Hosts serialize edits and rendering. Matrix recording cursor and per-recorder progress are distinct.
 *
 * Owned recorder state with borrowed matrix/input connections; do not copy or move.
 */
typedef struct
{
    asig_object base; /**< Owned scheduling state and silent output buffer. */
    asig_matrix *matrix; /**< Borrowed writable stable descriptor. */
    const asig_stream *input; /**< Borrowed source block. */
    size_t pointer; /**< Number of samples recorded since play. */
    size_t delay; /**< Initial sample delay. */
    size_t delay_count; /**< Samples consumed by the delay since play. */
    int recording_active; /**< Completion-trigger eligibility, independent of stream scheduling. */
    asig_sample fade_time; /**< Clamped fade duration in seconds. */
    asig_sample fade_samples; /**< Rounded sample-precision fade length. */
    asig_sample *triggers; /**< Owned block of completion triggers. */
    asig_sample *scratch; /**< Owned block used to gather delayed/faded input. */
} asig_matrix_rec;

/**
 * @brief Initialize an inactive, silent one-shot recorder with owned trigger and scratch blocks.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive rate in Hz.
 * @param frames Positive processing block length in samples.
 * @param matrix Borrowed initialized writable matrix; owner must outlive the connection.
 * @param input Borrowed stream of at least frames samples; provider must outlive the connection.
 * @param fade_time Finite nonnegative fade duration in seconds; clamped to half the matrix duration.
 * @param delay Nonnegative initial delay in samples.
 * @param allocator Callbacks to copy, or NULL for standard allocation.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_matrix_rec_init(
    asig_matrix_rec *self,
    double sample_rate,
    int frames,
    asig_matrix *matrix,
    const asig_stream *input,
    asig_sample fade_time,
    size_t delay,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from effective server configuration without registering the stream.
 * @param self Uninitialized or destroyed storage.
 * @param server Initialized server; rate/block size are snapshotted.
 * @param matrix Borrowed initialized writable matrix.
 * @param input Borrowed stream matching the effective block size.
 * @param fade_time Finite nonnegative fade duration in seconds.
 * @param delay Initial delay in samples.
 * @param allocator Callbacks to copy, or NULL for standard allocation.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_matrix_rec_init_from_server(
    asig_matrix_rec *self,
    const asig_server *server,
    asig_matrix *matrix,
    const asig_stream *input,
    asig_sample fade_time,
    size_t delay,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release owned blocks; borrowed storage is unchanged.
 * @param self Initialized, destroyed, or zero-initialized recorder; NULL is accepted.
 */
void asig_matrix_rec_destroy(asig_matrix_rec *self);

/**
 * @brief Record a block and clear/update completion triggers without allocating.
 *
 * Exact block fills trigger at sample zero of the following block; partial fills trigger at the last
 * available logical sample position. Completion does not unregister the silent processing stream.
 * Shrink clamps recording progress to the new end and the effective fade to the new dimensions.
 *
 * @param self Initialized recorder with live connections; hosts serialize edits and rendering.
 */
void asig_matrix_rec_process(asig_matrix_rec *self);

/**
 * @brief Reset per-recorder progress and delay and start the processing stream.
 * @param self Initialized recorder. The matrix's shared recording cursor is unchanged.
 */
void asig_matrix_rec_play(asig_matrix_rec *self);

/**
 * @brief Reset progress, delay, and completion eligibility without changing scheduling.
 * @param self Initialized recorder; use before scheduled play when the host supplies wait/duration counts.
 */
void asig_matrix_rec_reset(asig_matrix_rec *self);

/**
 * @brief Replace the recording destination while retaining progress and initial fade settings.
 * @param self Initialized recorder.
 * @param matrix Borrowed initialized writable matrix; must outlive its connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current matrix.
 */
asig_status asig_matrix_rec_set_matrix(asig_matrix_rec *self, asig_matrix *matrix);

/**
 * @brief Replace the input stream without resetting recording progress.
 * @param self Initialized recorder.
 * @param source Borrowed stream with at least base.bufsize samples; must outlive its connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current input.
 */
asig_status asig_matrix_rec_set_input(asig_matrix_rec *self, const asig_stream *source);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_MATRIX_REC_H
