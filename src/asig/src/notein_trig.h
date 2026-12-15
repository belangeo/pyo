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

/** @file notein_trig.h
 * @brief Independent note-on/off trigger view.
 */
#ifndef ASIG_NOTEIN_TRIG_H
#define ASIG_NOTEIN_TRIG_H

#include "output.h"
#include "midi_note.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Provides the note-on or note-off trigger output of asig_notein.
 *
 * See asig_notein for the signal generation or processing behavior.
 *
 * Keep initialized storage stable and serialize edits, processing and destruction. Borrowed input, provider and callback
 * owners outlive their connections. Processing allocates nothing and calls no host callbacks.
 * Configuration is copied from the handler. The view neither advances nor consumes events and uses
 * output.base for independent arithmetic and scheduling. Keep the handler alive until destruction.
 *
 * Independent note-on/off trigger view.
 */
typedef struct asig_notein_trig
{
    asig_output output; /**< Owned scheduling, fixed configuration and output storage. */
} asig_notein_trig;

/**
 * @brief Initialize inactive, unregistered storage with configured initial held values.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param handler Initialized borrowed handler; owner outlives this view.
 * @param voice Voice index within the handler.
 * @param mode Zero selects pitch/note-on; one selects velocity/note-off.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_notein_trig_init(
    asig_notein_trig *self,
    const asig_midi_note *handler,
    int voice,
    int mode,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation; only explicitly configured native callbacks are invoked.
 * @param self Initialized object with live providers; host serializes all access.
 */
void asig_notein_trig_process(asig_notein_trig *self);

/**
 * @brief Unregister and free owned storage; disconnect consumers first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_notein_trig_destroy(asig_notein_trig *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_NOTEIN_TRIG_H
