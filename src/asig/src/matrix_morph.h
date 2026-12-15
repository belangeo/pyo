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

/** @file matrix_morph.h
 * @brief Block-rate interpolation between prepared live matrix connections.
 */
#ifndef ASIG_MATRIX_MORPH_H
#define ASIG_MATRIX_MORPH_H

#include "matrix.h"
#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Morphs between multiple matrices.
 *
 * Uses an index into a list of matrices to morph between adjacent matrices in the list. The resulting
 * morphed function is written into the `matrix` object at the beginning of each buffer size. The
 * matrices in the list and the resulting matrix must be equal in size.
 *
 * Keep initialized storage stable and serialize all edits and processing. Input and matrix owners outlive
 * connections. Source membership changes require set_sources; source sample edits/resizes remain visible.
 * Each block uses input sample zero, clipped to [0,0.999999], to select adjacent sources. NaN skips writing.
 * Selected sources must match destination dimensions. A grown destination beyond scratch capacity skips
 * writing until set_matrix prepares sufficient storage. Writes use the destination's shared recording cursor
 * and guard-update policy. Source/destination aliasing is supported by a complete pre-write snapshot.
 *
 * Owned morphing writer with a copied list of borrowed live matrix descriptors.
 */
typedef struct
{
    asig_object base; /**< Owned scheduling, configuration and silent output. */
    asig_matrix *matrix; /**< Borrowed writable destination descriptor. */
    const asig_stream *input; /**< Borrowed readable morph-index control. */
    const asig_matrix **sources; /**< Owned pointer-array snapshot; pointed-to descriptors remain borrowed. */
    size_t source_count; /**< Prepared source count, at least two and at most INT_MAX. */
    asig_sample *scratch; /**< Owned interpolation snapshot. */
    size_t capacity; /**< Scratch capacity in logical samples. */
} asig_matrix_morph;

/**
 * @brief Initialize an inactive, unregistered morphing writer and copy its source pointer list.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive input block length in samples.
 * @param matrix Borrowed valid writable destination; owner outlives connection.
 * @param input Borrowed readable stream with at least frames samples; only sample zero is read each block.
 * @param sources Readable array of source_count valid matrix descriptors matching matrix dimensions; owners outlive connection.
 * @param source_count Source count from two through INT_MAX; pointer-array allocation must fit size_t.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; source array may be released on return.
 */
asig_status asig_matrix_morph_init(
    asig_matrix_morph *self,
    double sample_rate,
    int frames,
    asig_matrix *matrix,
    const asig_stream *input,
    const asig_matrix *const *sources,
    size_t source_count,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration and copy source membership without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; later configuration changes do not reconfigure self.
 * @param matrix Borrowed valid writable destination; owner outlives connection.
 * @param input Borrowed readable stream matching the effective block length; provider outlives connection.
 * @param sources Readable array of source_count valid matching matrix descriptors; owners outlive connection.
 * @param source_count Source count from two through INT_MAX; pointer-array allocation must fit size_t.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_matrix_morph_init_from_server(
    asig_matrix_morph *self,
    const asig_server *server,
    asig_matrix *matrix,
    const asig_stream *input,
    const asig_matrix *const *sources,
    size_t source_count,
    const asig_allocator *allocator
);

/**
 * @brief Compute a complete morphed snapshot and record it without allocation or host callbacks.
 * @param self Initialized writer with live providers; mismatched selected dimensions or NaN control skip writes.
 */
void asig_matrix_morph_process(asig_matrix_morph *self);

/**
 * @brief Prepare scratch for a replacement destination, preserving input and source membership.
 * @param self Initialized writer.
 * @param matrix Borrowed valid destination matching all prepared sources; owner outlives connection.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure preserves destination and scratch.
 */
asig_status asig_matrix_morph_set_matrix(asig_matrix_morph *self, asig_matrix *matrix);

/**
 * @brief Replace the prepared source pointer list transactionally without changing destination or scheduling.
 * @param self Initialized writer.
 * @param sources Readable array of source_count valid matrices matching the destination; owners outlive connection.
 * @param source_count Source count from two through INT_MAX; pointer-array allocation must fit size_t.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure preserves all connections.
 */
asig_status asig_matrix_morph_set_sources(
    asig_matrix_morph *self,
    const asig_matrix *const *sources,
    size_t source_count
);

/**
 * @brief Replace the morph-index signal without changing matrices, cursor or scheduling.
 * @param self Initialized writer.
 * @param input Borrowed readable stream with at least base.bufsize samples; provider outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the input.
 */
asig_status asig_matrix_morph_set_input(asig_matrix_morph *self, const asig_stream *input);

/**
 * @brief Unregister and free owned pointer/scratch arrays; borrowed matrices remain unchanged.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_matrix_morph_destroy(asig_matrix_morph *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_MATRIX_MORPH_H
