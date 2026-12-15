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

/** @file midictl.h
 * @brief Sample-positioned MIDI controller value stream.
 */
#ifndef ASIG_MIDICTL_H
#define ASIG_MIDICTL_H

#include "object.h"
#include "server.h"
#include "midi_input.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Get the current value of a Midi controller.
 *
 * Sample-positioned MIDI controller value stream.
 *
 * Get the current value of a controller and optionally map it inside a specified range.
 *
 * Keep initialized storage stable and serialize edits, processing and destruction. Borrowed input, provider and callback
 * owners outlive their connections. Processing allocates nothing and calls no host callbacks.
 * Events retain input order and use clamped sample positions. Scale changes affect the next matching
 * event; held values are not recomputed by range edits. Use base arithmetic and scheduling APIs.
 */
typedef struct asig_midictl
{
    asig_object base; /**< Owned scheduling, fixed configuration and output storage. */
    const asig_midi_input *midi_input; /**< Borrowed published host MIDI block. */
    int ctl_number; /**< Selected controller number; scanners use minus one before selection. */
    int channel; /**< MIDI channel: zero for omni, otherwise 1 through 16. */
    asig_sample min_scale; /**< Finite scaling endpoint; applied on the next matching MIDI event. */
    asig_sample max_scale; /**< Finite scaling endpoint; inversion is allowed. */
    asig_sample value; /**< Held sample-precision value before output arithmetic. */
} asig_midictl;

/**
 * @brief Initialize inactive, unregistered storage with configured initial held values.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocation products must fit size_t.
 * @param midi_input Borrowed valid host descriptor; host updates metadata before processing; owner outlives self.
 * @param ctl_number Controller number from 0 through 127.
 * @param min_scale Finite output scaling minimum.
 * @param max_scale Finite output scaling maximum.
 * @param value Finite initial held output value.
 * @param channel Channel from 0 (omni) through 16.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_midictl_init(
    asig_midictl *self,
    double sample_rate,
    int frames,
    const asig_midi_input *midi_input,
    int ctl_number,
    asig_sample min_scale,
    asig_sample max_scale,
    asig_sample value,
    int channel,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective native server configuration; later changes do not reconfigure self.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; effective configuration is snapshotted without registration.
 * @param midi_input Borrowed valid host descriptor; host updates metadata before processing; owner outlives self.
 * @param ctl_number Controller number from 0 through 127.
 * @param min_scale Finite output scaling minimum.
 * @param max_scale Finite output scaling maximum.
 * @param value Finite initial held output value.
 * @param channel Channel from 0 (omni) through 16.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_midictl_init_from_server(
    asig_midictl *self,
    const asig_server *server,
    const asig_midi_input *midi_input,
    int ctl_number,
    asig_sample min_scale,
    asig_sample max_scale,
    asig_sample value,
    int channel,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation; only explicitly configured native callbacks are invoked.
 * @param self Initialized object with live providers; host serializes all access.
 */
void asig_midictl_process(asig_midictl *self);

/**
 * @brief Unregister and free owned storage; disconnect consumers first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_midictl_destroy(asig_midictl *self);

/**
 * @brief Validate and replace a scalar setting without changing scheduling.
 * @param self Initialized object.
 * @param value Held sample-precision value before output arithmetic.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the previous setting unchanged.
 */
asig_status asig_midictl_set_value(asig_midictl *self, asig_sample value);

/**
 * @brief Validate and replace a scalar setting without changing scheduling.
 * @param self Initialized object.
 * @param value Finite scaling endpoint; applied on the next matching MIDI event.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the previous setting unchanged.
 */
asig_status asig_midictl_set_min_scale(asig_midictl *self, asig_sample value);

/**
 * @brief Validate and replace a scalar setting without changing scheduling.
 * @param self Initialized object.
 * @param value Finite scaling endpoint; inversion is allowed.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the previous setting unchanged.
 */
asig_status asig_midictl_set_max_scale(asig_midictl *self, asig_sample value);

/**
 * @brief Validate and replace a scalar setting without changing scheduling.
 * @param self Initialized object.
 * @param value Selected controller number; scanners use minus one before selection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the previous setting unchanged.
 */
asig_status asig_midictl_set_ctl_number(asig_midictl *self, int value);

/**
 * @brief Validate and replace a scalar setting without changing scheduling.
 * @param self Initialized object.
 * @param value Channel zero for omni, or a one-based channel from 1 through 16.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the previous setting unchanged.
 */
asig_status asig_midictl_set_channel(asig_midictl *self, int value);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_MIDICTL_H
