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

/** @file record.h
 * @brief Native Record processing and owned recording/playback state.
 */
#ifndef ASIG_RECORD_H
#define ASIG_RECORD_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Writes input sound to an audio file on disk.
 *
 * Records the configured input streams into the output file's channels.
 *
 * Initialize before use; keep initialized storage stationary. Serialize all rendering, edits,
 * preparation and destruction. Providers outlive their connections. Initialization leaves the
 * stream inactive/unregistered and snapshots the rate/block length. Processing allocates nothing
 * and invokes no host callbacks or file I/O. Use base scheduling and arithmetic where applicable.
 * Retrieve completed interleaved chunks outside rendering; partial final chunks are deliberately dropped.
 * The ordinary output stays zero and base output arithmetic is not applied.
 *
 * Record with owned buffers and borrowed live source descriptors.
 */
typedef struct
{
    asig_object base; /**< Owned output, scheduling, allocator and arithmetic. */
    const asig_stream **inputs; /**< Owned snapshot of borrowed input descriptors. */
    size_t input_count; /**< Number of ordered input connections, including duplicates. */
    int channels; /**< Positive interleaved output channel count. */
    int buffering; /**< Positive number of blocks per completed chunk. */
    int count; /**< Blocks accumulated in the current chunk. */
    size_t items; /**< Samples in the owned interleaved chunk buffer. */
    asig_sample *buffer; /**< Owned interleaved output chunk; partial final chunks are not submitted. */
} asig_record;

/**
 * @brief Atomically replace borrowed input connections, preserving numerical history.
 * @param self Initialized object with retained providers, except init/destroy as specified below.
 * @param inputs Readable array of borrowed streams with at least the configured block length; copied before return. NULL is allowed for zero inputs.
 * @param count Source count from zero through INT_MAX; allocation products must fit size_t.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve prior settings and owned history.
 */
asig_status asig_record_set_inputs(asig_record *self, const asig_stream *const *inputs, size_t count);

/**
 * @brief Process one complete block using prepared storage and retained providers.
 * @param self Initialized object with retained providers, except init/destroy as specified below.
 */
void asig_record_process(asig_record *self);

/**
 * @brief Read a complete interleaved chunk without consuming it or performing file I/O.
 * @param self Initialized object, or NULL; retain it while reading borrowed storage.
 * @param items Optional output sample count; receives zero unless a complete chunk is available.
 * @return Borrowed storage, or NULL when unavailable/self is NULL; valid until the next process/edit or destruction.
 */
const asig_sample *asig_record_get_chunk(const asig_record *self, size_t *items);

/**
 * @brief Initialize uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param self Uninitialized or destroyed storage; keep initialized storage stationary; failure leaves it destroyable.
 * @param sample_rate Finite positive sample rate in Hz.
 * @param frames Positive block length in samples; all allocation products must fit size_t.
 * @param channels Positive interleaved output channel count; source j contributes to channel j modulo channels.
 * @param buffering Positive number of full blocks to pack before returning a completed chunk.
 * @param inputs Readable array of borrowed streams with at least frames samples; copied before return. NULL is allowed for zero inputs.
 * @param input_count Number of ordered sources, at most INT_MAX; duplicates are significant.
 * @param allocator Callbacks to copy, or NULL for defaults; context remains host-owned and outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve prior settings and owned history.
 */
asig_status asig_record_init(
    asig_record *self,
    double sample_rate,
    int frames,
    int channels,
    int buffering,
    const asig_stream *const *inputs,
    size_t input_count,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from effective server configuration without registering a stream.
 * @param self Uninitialized or destroyed storage; keep initialized storage stationary; failure leaves it destroyable.
 * @param server Initialized server whose effective sample rate and block length are copied; NULL fails.
 * @param channels Positive interleaved output channel count; source j contributes to channel j modulo channels.
 * @param buffering Positive number of full blocks to pack before returning a completed chunk.
 * @param inputs Readable array of borrowed streams with at least the effective block length; copied before return. NULL is allowed for zero inputs.
 * @param input_count Number of ordered sources, at most INT_MAX; duplicates are significant.
 * @param allocator Callbacks to copy, or NULL for defaults; context remains host-owned and outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve prior settings and owned history.
 */
asig_status asig_record_init_from_server(
    asig_record *self,
    const asig_server *server,
    int channels,
    int buffering,
    const asig_stream *const *inputs,
    size_t input_count,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release owned buffers; NULL, zeroed and repeated destruction are accepted.
 * @param self Initialized, zeroed or destroyed storage, or NULL; disconnect consumers before destruction.
 */
void asig_record_destroy(asig_record *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_RECORD_H
