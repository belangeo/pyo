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

/** @file table_rec.h
 * @brief TableRec native processing.
 */
#ifndef ASIG_TABLE_REC_H
#define ASIG_TABLE_REC_H

#include "object.h"
#include "table.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief TableRec is for writing samples into a previously created table.
 *
 * See `NewTable` to create an empty table.
 *
 * The host starts recording through stream scheduling. Recording continues until the table is full. Call
 * asig_table_rec_reset() before starting again to overwrite previously recorded values. Stopping the
 * stream stops recording.
 *
 * Owns table storage and configuration; do not move or copy initialized objects.
 */
typedef struct
{
    asig_object base; /**< Owned output, arithmetic and scheduling state. */
    asig_table *table; /**< Borrowed stable writable destination. */
    const asig_stream *input; /**< Borrowed compatible input. */
    ptrdiff_t pointer; /**< Recorded logical sample count. */
    int active; /**< Completion eligibility. */
    asig_sample *triggers; /**< Owned completion-trigger block. */
    asig_sample fade_time; /**< Initial clamped fade duration in seconds. */
    asig_sample fade_samples; /**< Initial floored fade length. */
    asig_sample *time; /**< Owned recording-position block. */
    asig_sample *scratch; /**< Owned one-block recording scratch. */
} asig_table_rec;

/**
 * @brief Initialize an inactive, unregistered processor with borrowed connections.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive fixed block length in samples.
 * @param table Initialized writable descriptor; its owner must outlive the connection.
 * @param input Initialized stream with at least frames samples; its provider must outlive the connection.
 * @param fade_time Finite nonnegative seconds, clamped below half the table duration.
 * @param allocator Copied callbacks or NULL for default; context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_table_rec_init(
    asig_table_rec *self,
    double sample_rate,
    int frames,
    asig_table *table,
    const asig_stream *input,
    asig_sample fade_time,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release owned buffers without destroying borrowed sources or tables.
 * @param self Initialized, zero-initialized or destroyed storage; NULL is accepted.
 */
void asig_table_rec_destroy(asig_table_rec *self);

/**
 * @brief Process a complete block with current borrowed descriptors.
 * @param self Initialized processor with live connections; serialize processing and edits.
 * Does not allocate or call host code. Resizing a destination clamps progress to its new end.
 */
void asig_table_rec_process(asig_table_rec *self);

/**
 * @brief Replace the destination descriptor while retaining numerical history.
 * @param self Initialized processor; serialize access with rendering.
 * @param table Initialized writable stable descriptor, borrowed until replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_table_rec_set_table(asig_table_rec *self, asig_table *table);

/**
 * @brief Replace the audio input while retaining numerical history.
 * @param self Initialized processor; serialize access with rendering.
 * @param input Borrowed compatible stream of at least base.bufsize samples.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_table_rec_set_input(asig_table_rec *self, const asig_stream *input);

/**
 * @brief Reset recording progress before scheduling play, retaining the last recorded value.
 * @param self Initialized processor. Also resets the shared table cursor and position block.
 */
void asig_table_rec_reset(asig_table_rec *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_TABLE_REC_H
