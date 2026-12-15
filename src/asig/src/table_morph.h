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

/** @file table_morph.h
 * @brief TableMorph native processing.
 */
#ifndef ASIG_TABLE_MORPH_H
#define ASIG_TABLE_MORPH_H

#include "object.h"
#include "table.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Morphs between multiple tables.
 *
 * Uses an index into a list of tables to morph between adjacent tables in the list. The resulting
 * morphed function is written into the `table` object at the beginning of each buffer size. The tables
 * in the list and the resulting table must be equal in size.
 *
 * Owns table storage and configuration; do not move or copy initialized objects.
 */
typedef struct
{
    asig_object base; /**< Owned output, arithmetic and scheduling state. */
    asig_table *table; /**< Borrowed stable writable destination. */
    const asig_stream *input; /**< Borrowed compatible input. */
    const asig_table **sources; /**< Owned descriptor array; underlying tables remain borrowed. */
    size_t source_count; /**< At least two source descriptors. */
    asig_sample *scratch; /**< Owned full-destination interpolation scratch. */
    size_t capacity; /**< Available scratch samples. */
} asig_table_morph;

/**
 * @brief Initialize an inactive, unregistered processor with borrowed connections.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive fixed block length in samples.
 * @param table Initialized writable descriptor; its owner must outlive the connection.
 * @param input Initialized stream with at least frames samples; its provider must outlive the connection.
 * @param sources Borrowed stable descriptors, copied into owned pointer storage. Owners must outlive connections.
 * @param count Number of source descriptors, at least two.
 * @param allocator Copied callbacks or NULL for default; context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_table_morph_init(
    asig_table_morph *self,
    double sample_rate,
    int frames,
    asig_table *table,
    const asig_stream *input,
    const asig_table *const *sources,
    size_t count,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release owned buffers without destroying borrowed sources or tables.
 * @param self Initialized, zero-initialized or destroyed storage; NULL is accepted.
 */
void asig_table_morph_destroy(asig_table_morph *self);

/**
 * @brief Process a complete block with current borrowed descriptors.
 * @param self Initialized processor with live connections; serialize processing and edits.
 * Scratch grows when the destination grows; this control-rate operation may allocate. Allocation failure skips the write.
 */
void asig_table_morph_process(asig_table_morph *self);

/**
 * @brief Replace the destination descriptor while retaining numerical history.
 * @param self Initialized processor; serialize access with rendering.
 * @param table Initialized writable stable descriptor, borrowed until replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_table_morph_set_table(asig_table_morph *self, asig_table *table);

/**
 * @brief Replace the audio input while retaining numerical history.
 * @param self Initialized processor; serialize access with rendering.
 * @param input Borrowed compatible stream of at least base.bufsize samples.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_table_morph_set_input(asig_table_morph *self, const asig_stream *input);

/**
 * @brief Atomically replace the copied source descriptor array.
 * @param self Initialized processor; serialize with rendering.
 * @param sources Array of live borrowed table descriptors; owners must outlive connection.
 * @param count At least two source descriptors, representable as an int.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure preserves sources.
 */
asig_status asig_table_morph_set_sources(asig_table_morph *self, const asig_table *const *sources, size_t count);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_TABLE_MORPH_H
