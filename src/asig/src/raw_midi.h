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

/** @file raw_midi.h
 * @brief Raw MIDI byte callback dispatcher.
 */
#ifndef ASIG_RAW_MIDI_H
#define ASIG_RAW_MIDI_H

#include "object.h"
#include "server.h"
#include "midi_input.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Raw MIDI handler.
 *
 * Raw MIDI byte callback dispatcher.
 *
 * Calls a host callback for each raw MIDI event, supplying status, data1 and data2 for further
 * processing.
 *
 * Keep initialized storage stable and serialize edits, processing and destruction. Borrowed input, provider and callback
 * owners outlive their connections. Native decoding allocates nothing; configured callbacks perform host work.
 */
typedef struct asig_raw_midi
{
    asig_object base; /**< Owned scheduling, fixed configuration and output storage. */
    const asig_midi_input *midi_input; /**< Borrowed published host MIDI block. */
    void *object; /**< Borrowed callback owner. */
    asig_midi_raw_fn callback; /**< Optional raw-byte callback. */
} asig_raw_midi;

/**
 * @brief Initialize inactive, unregistered storage with configured initial held values.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocation products must fit size_t.
 * @param midi_input Borrowed valid host descriptor; host updates metadata before processing; owner outlives self.
 * @param callback Optional serialized raw-event callback; no allocation occurs in native decoding.
 * @param object Borrowed callback owner, kept alive throughout processing.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_raw_midi_init(
    asig_raw_midi *self,
    double sample_rate,
    int frames,
    const asig_midi_input *midi_input,
    asig_midi_raw_fn callback,
    void *object,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective native server configuration; later changes do not reconfigure self.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; effective configuration is snapshotted without registration.
 * @param midi_input Borrowed valid host descriptor; host updates metadata before processing; owner outlives self.
 * @param callback Optional serialized raw-event callback; no allocation occurs in native decoding.
 * @param object Borrowed callback owner, kept alive throughout processing.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_raw_midi_init_from_server(
    asig_raw_midi *self,
    const asig_server *server,
    const asig_midi_input *midi_input,
    asig_midi_raw_fn callback,
    void *object,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation; only explicitly configured native callbacks are invoked.
 * @param self Initialized object with live providers; host serializes all access.
 */
void asig_raw_midi_process(asig_raw_midi *self);

/**
 * @brief Unregister and free owned storage; disconnect consumers first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_raw_midi_destroy(asig_raw_midi *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_RAW_MIDI_H
