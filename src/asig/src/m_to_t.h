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

/** @file m_to_t.h
 * @brief Native MToT processing.
 */
#ifndef ASIG_M_TO_T_H
#define ASIG_M_TO_T_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Returns the transposition factor equivalent to a midi note.
 *
 * Returns the transposition factor equivalent to a midi note. If the midi note equal the `centralkey`
 * argument, the output is 1.0.
 *
 * Convert MIDI notes to ratios relative to central_key. The initial cached input zero returns 8.1757989156437.
 * Changing central_key does not invalidate the cached note; the next changed note uses the new key.
 * Initialize before use, retain connected providers, and serialize edits with rendering.
 *
 * Owns MToT processing state and buffers.
 */
typedef struct asig_m_to_t
{
    asig_object base; /**< Owned scheduling, arithmetic and output storage. */
    const asig_stream *input_stream; /**< Borrowed input; provider must outlive its connection. */
    asig_sample central_key; /**< Reference MIDI note, initially 60; edits do not invalidate the note cache. */
    asig_sample last_midi; /**< Cached input MIDI note, initially zero. */
    asig_sample current_freq; /**< Cached conversion result; initially 8.1757989156437. */
    void (*process)(struct asig_m_to_t *self); /**< Cached numerical kernel. */
} asig_m_to_t;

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
asig_status asig_m_to_t_init(asig_m_to_t *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Snapshot effective server configuration without registering the stream.
 * @param self Uninitialized or destroyed object; failed initialization is safe to destroy.
 * @param server Initialized borrowed server; effective rate/block length are copied.
 * @param allocator Copied callbacks or NULL for default; context remains host-owned and must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_m_to_t_init_from_server(
    asig_m_to_t *self,
    const asig_server *server,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release owned buffers, leaving borrowed providers untouched.
 * @param self Initialized, zero-initialized or destroyed object; NULL is accepted.
 */
void asig_m_to_t_destroy(asig_m_to_t *self);

/**
 * @brief Process the configured output block without allocating.
 * Uses cached numerical and output-arithmetic dispatch; no host callbacks are invoked.
 * @param self Initialized processor with live compatible providers; serialize access with edits.
 */
void asig_m_to_t_process(asig_m_to_t *self);

/**
 * @brief Replace the input control or connection without resetting history.
 * @param self Initialized processor with serialized access.
 * @param value Ignored for a required stream.
 * @param source Required borrowed stream of at least base.bufsize samples; retain its provider until replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current configuration.
 */
asig_status asig_m_to_t_set_input(asig_m_to_t *self, double value, const asig_stream *source);

/**
 * @brief Change the reference key without invalidating the held input conversion.
 * @param self Initialized processor.
 * @param key Reference MIDI key; the next changed input note uses it.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current configuration.
 */
asig_status asig_m_to_t_set_central_key(asig_m_to_t *self, asig_sample key);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_M_TO_T_H
