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

/** @file ctl_scan2.h
 * @brief Controller/channel change scanner with optional native callbacks.
 */
#ifndef ASIG_CTL_SCAN2_H
#define ASIG_CTL_SCAN2_H

#include "object.h"
#include "server.h"
#include "midi_input.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Scans incoming MIDI channels and controller numbers.
 *
 * Controller/channel change scanner with optional native callbacks.
 *
 * Sends each detected channel and controller number to a host callback, for example to implement MIDI
 * Learn.
 *
 * Keep initialized storage stable and serialize edits, processing and destruction. Borrowed input, provider and callback
 * owners outlive their connections. Native decoding allocates nothing; configured callbacks perform host work.
 */
typedef struct asig_ctl_scan2
{
    asig_object base; /**< Owned scheduling, fixed configuration and output storage. */
    const asig_midi_input *midi_input; /**< Borrowed published host MIDI block. */
    int ctl_number; /**< Selected controller number; scanners use minus one before selection. */
    int midi_channel; /**< Last selected one-based channel, or minus one before selection. */
    int print_enabled; /**< Only one enables the per-event print callback. */
    void *object; /**< Borrowed callback owner. */
    asig_midi_ctl_fn on_change; /**< Optional changed-controller callback. */
    asig_midi_ctl_fn on_print; /**< Optional per-controller-event callback. */
} asig_ctl_scan2;

/**
 * @brief Initialize inactive, unregistered storage with configured initial held values.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocation products must fit size_t.
 * @param midi_input Borrowed valid host descriptor; host updates metadata before processing; owner outlives self.
 * @param on_change Optional serialized callback for changed controller selections.
 * @param on_print Optional serialized callback for every matching event when print_enabled equals one.
 * @param object Borrowed callback owner, kept alive throughout processing.
 * @param print_enabled Only one enables per-event print callback dispatch.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_ctl_scan2_init(
    asig_ctl_scan2 *self,
    double sample_rate,
    int frames,
    const asig_midi_input *midi_input,
    asig_midi_ctl_fn on_change,
    asig_midi_ctl_fn on_print,
    void *object,
    int print_enabled,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective native server configuration; later changes do not reconfigure self.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; effective configuration is snapshotted without registration.
 * @param midi_input Borrowed valid host descriptor; host updates metadata before processing; owner outlives self.
 * @param on_change Optional serialized callback for changed controller selections.
 * @param on_print Optional serialized callback for every matching event when print_enabled equals one.
 * @param object Borrowed callback owner, kept alive throughout processing.
 * @param print_enabled Only one enables per-event print callback dispatch.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_ctl_scan2_init_from_server(
    asig_ctl_scan2 *self,
    const asig_server *server,
    const asig_midi_input *midi_input,
    asig_midi_ctl_fn on_change,
    asig_midi_ctl_fn on_print,
    void *object,
    int print_enabled,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation; only explicitly configured native callbacks are invoked.
 * @param self Initialized object with live providers; host serializes all access.
 */
void asig_ctl_scan2_process(asig_ctl_scan2 *self);

/**
 * @brief Unregister and free owned storage; disconnect consumers first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_ctl_scan2_destroy(asig_ctl_scan2 *self);

/**
 * @brief Reset deduplication history.
 * @param self Initialized scanner.
 */
void asig_ctl_scan2_reset(asig_ctl_scan2 *self);

/**
 * @brief Select print callback dispatch without changing deduplication history.
 * @param self Initialized scanner.
 * @param value Only one enables per-event print callback dispatch.
 */
void asig_ctl_scan2_set_toprint(asig_ctl_scan2 *self, int value);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_CTL_SCAN2_H
