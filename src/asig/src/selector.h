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

/** @file selector.h
 * @brief selector audio processor.
 */
#ifndef ASIG_SELECTOR_H
#define ASIG_SELECTOR_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Audio selector.
 *
 * Selector takes multiple audio signals in input and interpolates between them to generate a single
 * output.
 *
 * selector with owned connection snapshots; processing allocates nothing and calls no host code.
 */
typedef struct asig_selector
{
    asig_object base; /**< Owned output, arithmetic and scheduling. */
    const asig_stream **sources; /**< Owned array of borrowed descriptors. */
    size_t source_count; /**< Prepared source count. */
    double voice; /**< Scalar selection position. */
    const asig_stream *voice_source; /**< Borrowed optional audio selection. */
    int mode; /**< Zero is equal-power, nonzero is linear. */
    void (*process)(struct asig_selector *self); /**< Cached scalar/audio dispatch. */
} asig_selector;

/**
 * @brief Initialize an inactive object without registering its stream.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive sample rate in Hz.
 * @param frames Positive block length in samples.
 * @param sources Array of borrowed compatible streams, copied before commit; each owner must outlive the connection.
 * @param count At least two sources.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve existing state.
 */
asig_status asig_selector_init(
    asig_selector * self,
    double sample_rate,
    int frames,
    const asig_stream *const * sources,
    size_t count,
    const asig_allocator * allocator
);

/**
 * @brief Initialize using a snapshot of the effective server configuration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param server Initialized server whose effective rate and block size are copied.
 * @param sources Array of borrowed compatible streams, copied before commit; each owner must outlive the connection.
 * @param count At least two sources.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve existing state.
 */
asig_status asig_selector_init_from_server(
    asig_selector * self,
    const asig_server * server,
    const asig_stream *const * sources,
    size_t count,
    const asig_allocator * allocator
);

/**
 * @brief Atomically replace the descriptor snapshot.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param sources Array of borrowed compatible streams, copied before commit; each owner must outlive the connection.
 * @param count At least two sources.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve existing state.
 */
asig_status asig_selector_set_sources(asig_selector * self, const asig_stream *const * sources, size_t count);

/**
 * @brief Generate a block and apply arithmetic; providers must already have rendered.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 */
void asig_selector_process(asig_selector * self);

/**
 * @brief Select a scalar or audio-rate position clipped to the source range.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param value Zero-based fractional position; NaN uses zero.
 * @param source Optional borrowed compatible audio position; NULL selects value.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_selector_set_voice(asig_selector * self, double value, const asig_stream * source);

/**
 * @brief Choose the gain law without resetting connections.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param mode Zero selects square-root equal power; any nonzero value selects linear interpolation.
 */
void asig_selector_set_mode(asig_selector * self, int mode);

/**
 * @brief Unregister and release owned state; borrowed sources are unchanged.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_selector_destroy(asig_selector * self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_SELECTOR_H
