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

/** @file trig_table_rec_time_stream.h
 * @brief Recording position output view.
 */
#ifndef ASIG_TRIG_TABLE_REC_TIME_STREAM_H
#define ASIG_TRIG_TABLE_REC_TIME_STREAM_H

#include "trig_table_rec.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Provides the recording position output of asig_trig_table_rec.
 *
 * See asig_trig_table_rec for the signal generation or processing behavior.
 *
 * Owns table storage and configuration; do not move or copy initialized objects.
 */
typedef struct
{
    asig_object base; /**< Owned scheduling, output and arithmetic. */
    const asig_trig_table_rec *source; /**< Borrowed recorder; its owner must outlive this view. */
} asig_trig_table_rec_time_stream;

/**
 * @brief Initialize an inactive, unregistered recording-position view.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length, equal to the producer block length.
 * @param source Borrowed initialized recorder; must outlive this view and remain stationary.
 * @param allocator Copied allocator or NULL for default; context must outlive self. May point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_trig_table_rec_time_stream_init(
    asig_trig_table_rec_time_stream *self,
    double sample_rate,
    int frames,
    const asig_trig_table_rec *source,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release output storage while leaving the source untouched.
 * @param self Initialized, zero-initialized or destroyed view; NULL is accepted.
 */
void asig_trig_table_rec_time_stream_destroy(asig_trig_table_rec_time_stream *self);

/**
 * @brief Copy the recorder's current position block and apply output arithmetic.
 * @param self Initialized view with a live source; serialize processing and edits.
 * Schedule the recorder before this view to observe current-block positions. Does not allocate or call host code.
 */
void asig_trig_table_rec_time_stream_process(asig_trig_table_rec_time_stream *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_TRIG_TABLE_REC_TIME_STREAM_H
