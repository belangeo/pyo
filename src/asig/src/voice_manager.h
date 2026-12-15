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

/** @file voice_manager.h
 * @brief voice manager audio processor.
 */
#ifndef ASIG_VOICE_MANAGER_H
#define ASIG_VOICE_MANAGER_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Polyphony voice manager.
 *
 * An input trigger requests a voice number. The output selects the first free voice, which remains
 * occupied until a trigger arrives in the corresponding release stream. Those release triggers usually
 * come from the process started by the selected voice. The number of release streams determines the
 * maximum number of voices. If no voice is free, the output is -1.0.
 *
 * voice manager with owned connection snapshots; processing allocates nothing and calls no host code.
 */
typedef struct asig_voice_manager
{
    asig_object base; /**< Owned output, arithmetic and scheduling. */
    const asig_stream **sources; /**< Owned array of borrowed descriptors. */
    size_t source_count; /**< Prepared source count. */
    const asig_stream *input; /**< Borrowed allocation trigger. */
    int *voices; /**< Owned busy flags, reset when triggers are replaced. */
} asig_voice_manager;

/**
 * @brief Initialize an inactive object without registering its stream.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive sample rate in Hz.
 * @param frames Positive block length in samples.
 * @param input Borrowed readable stream with at least frames samples; keep its owner alive while connected.
 * @param sources Array of borrowed compatible streams, copied before commit; each owner must outlive the connection.
 * @param count Number of release triggers; zero disables allocation.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve existing state.
 */
asig_status asig_voice_manager_init(
    asig_voice_manager * self,
    double sample_rate,
    int frames,
    const asig_stream * input,
    const asig_stream *const * sources,
    size_t count,
    const asig_allocator * allocator
);

/**
 * @brief Initialize using a snapshot of the effective server configuration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param server Initialized server whose effective rate and block size are copied.
 * @param input Borrowed readable stream with at least frames samples; keep its owner alive while connected.
 * @param sources Array of borrowed compatible streams, copied before commit; each owner must outlive the connection.
 * @param count Number of release triggers; zero disables allocation.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve existing state.
 */
asig_status asig_voice_manager_init_from_server(
    asig_voice_manager * self,
    const asig_server * server,
    const asig_stream * input,
    const asig_stream *const * sources,
    size_t count,
    const asig_allocator * allocator
);

/**
 * @brief Atomically replace the descriptor snapshot and clear busy flags.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param sources Array of borrowed compatible streams, copied before commit; each owner must outlive the connection.
 * @param count Number of release triggers; zero disables allocation.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve existing state.
 */
asig_status asig_voice_manager_set_sources(asig_voice_manager * self, const asig_stream *const * sources, size_t count);

/**
 * @brief Generate a block and apply arithmetic; providers must already have rendered.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 */
void asig_voice_manager_process(asig_voice_manager * self);

/**
 * @brief Replace the allocation trigger without changing busy flags.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param input Borrowed readable stream with at least frames samples; keep its owner alive while connected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_voice_manager_set_input(asig_voice_manager * self, const asig_stream * input);

/**
 * @brief Unregister and release owned state; borrowed sources are unchanged.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_voice_manager_destroy(asig_voice_manager * self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_VOICE_MANAGER_H
