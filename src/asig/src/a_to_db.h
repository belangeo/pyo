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

/** @file a_to_db.h
 * @brief Native AToDB processing.
 */
#ifndef ASIG_A_TO_DB_H
#define ASIG_A_TO_DB_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Returns the decibel equivalent of an amplitude value.
 *
 * Returns the decibel equivalent of an amplitude value, 1 = 0 dB. The `input` values are internally
 * clipped to 0.000001 so values less than or equal to 0.000001 return -120 dB.
 *
 * Convert linear amplitude to decibels, clamping values at or below 10^-6 to -120.
 * Initialize before use, retain connected providers, and serialize edits with rendering.
 *
 * Owns AToDB processing state and buffers.
 */
typedef struct asig_a_to_db
{
    asig_object base; /**< Owned scheduling, arithmetic and output storage. */
    const asig_stream *input_stream; /**< Borrowed input; provider must outlive its connection. */
    asig_sample last_amp; /**< Cached input linear amplitude, initially 10^-6. */
    asig_sample current_db; /**< Cached output decibels, initially 20*log10(last_amp). */
    void (*process)(struct asig_a_to_db *self); /**< Cached numerical kernel. */
} asig_a_to_db;

/**
 * @brief Initialize an inactive, unregistered utility processor.
 * Connect required providers before processing. Hosts serialize rendering and edits.
 * @param self Uninitialized or destroyed object; failure is safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive output processing rate in Hz.
 * @param frames Positive fixed output block length in samples.
 * @param allocator Copied allocator or NULL for default; may point inside self. Keep context alive until
 * destruction.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_a_to_db_init(asig_a_to_db *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Snapshot effective server configuration without registering the stream.
 * @param self Uninitialized or destroyed object; failed initialization is safe to destroy.
 * @param server Initialized borrowed server; effective rate/block length are copied.
 * @param allocator Copied callbacks or NULL for default; context remains host-owned and must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_a_to_db_init_from_server(
    asig_a_to_db *self,
    const asig_server *server,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release owned buffers, leaving borrowed providers untouched.
 * @param self Initialized, zero-initialized or destroyed object; NULL is accepted.
 */
void asig_a_to_db_destroy(asig_a_to_db *self);

/**
 * @brief Process the configured output block without allocating.
 * Uses cached numerical and output-arithmetic dispatch; no host callbacks are invoked.
 * @param self Initialized processor with live compatible providers; serialize access with edits.
 */
void asig_a_to_db_process(asig_a_to_db *self);

/**
 * @brief Replace the input control or connection without resetting history.
 * @param self Initialized processor with serialized access.
 * @param value Ignored for a required stream.
 * @param source Required borrowed stream of at least base.bufsize samples; retain its provider until replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current configuration.
 */
asig_status asig_a_to_db_set_input(asig_a_to_db *self, double value, const asig_stream *source);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_A_TO_DB_H
