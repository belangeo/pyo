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

/** @file notein.h
 * @brief Borrowed note pitch/velocity view with held transition state.
 */
#ifndef ASIG_NOTEIN_H
#define ASIG_NOTEIN_H

#include "object.h"
#include "server.h"
#include "midi_note.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Generates Midi note messages.
 *
 * From a Midi device, takes the notes in the range defined with `first` and `last` parameters, and
 * outputs up to `poly` noteon - noteoff streams in the `scale` format (Midi, hertz or transpo).
 *
 * Keep initialized storage stable and serialize edits, processing and destruction. Borrowed input, provider and callback
 * owners outlive their connections. Processing allocates nothing and calls no host callbacks.
 * Configuration must match the handler. Pitch views bypass arithmetic and retain their output when
 * the handler has no active pitch. Velocity views apply base arithmetic. Only the handler final block
 * state and most recent transition position are read; trigger views expose individual note events.
 *
 * Borrowed note pitch/velocity view with held transition state.
 */
typedef struct asig_notein
{
    asig_object base; /**< Owned scheduling, fixed configuration and output storage. */
    const asig_midi_note *handler; /**< Borrowed stable note allocator; provider outlives this view. */
    int voice; /**< Fixed valid handler voice index. */
    int mode; /**< Zero selects pitch; one selects velocity. */
    asig_sample last_value; /**< Last unscaled pitch/velocity state. */
    asig_sample last_pitch; /**< Last active pitch in the selected representation. */
} asig_notein;

/**
 * @brief Initialize inactive, unregistered storage with configured initial held values.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocation products must fit size_t.
 * @param handler Initialized borrowed handler; owner outlives this view.
 * @param voice Voice index within the handler.
 * @param mode Zero selects pitch/note-on; one selects velocity/note-off.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_notein_init(
    asig_notein *self,
    double sample_rate,
    int frames,
    const asig_midi_note *handler,
    int voice,
    int mode,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective native server configuration; later changes do not reconfigure self.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; effective configuration is snapshotted without registration.
 * @param handler Initialized borrowed handler; owner outlives this view.
 * @param voice Voice index within the handler.
 * @param mode Zero selects pitch/note-on; one selects velocity/note-off.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_notein_init_from_server(
    asig_notein *self,
    const asig_server *server,
    const asig_midi_note *handler,
    int voice,
    int mode,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation; only explicitly configured native callbacks are invoked.
 * @param self Initialized object with live providers; host serializes all access.
 */
void asig_notein_process(asig_notein *self);

/**
 * @brief Unregister and free owned storage; disconnect consumers first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_notein_destroy(asig_notein *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_NOTEIN_H
