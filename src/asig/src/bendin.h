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

/** @file bendin.h
 * @brief Sample-positioned MIDI pitch-bend stream.
 */
#ifndef ASIG_BENDIN_H
#define ASIG_BENDIN_H

#include "object.h"
#include "server.h"
#include "midi_input.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Get the current value of the pitch bend controller.
 *
 * Sample-positioned MIDI pitch-bend stream.
 *
 * Get the current value of the pitch bend controller and optionally maps it inside a specified range.
 *
 * Keep initialized storage stable and serialize edits, processing and destruction. Borrowed input, provider and callback
 * owners outlive their connections. Processing allocates nothing and calls no host callbacks.
 * Scale zero emits semitone offsets and starts at zero; scale one emits transpose ratios and starts
 * at one. Input order and clamped sample positions are retained. Scale/range edits do not recompute the
 * held value until the next matching event. Use base arithmetic and scheduling APIs.
 */
typedef struct asig_bendin
{
    asig_object base; /**< Owned scheduling, fixed configuration and output storage. */
    const asig_midi_input *midi_input; /**< Borrowed published host MIDI block. */
    int channel; /**< MIDI channel: zero for omni, otherwise 1 through 16. */
    int scale; /**< Pitch representation selector; replace through set_scale. */
    asig_sample range; /**< Finite bend span in semitones, from zero up to but excluding 128. */
    asig_sample value; /**< Held sample-precision value before output arithmetic. */
} asig_bendin;

/**
 * @brief Initialize inactive, unregistered storage with configured initial held values.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocation products must fit size_t.
 * @param midi_input Borrowed valid host descriptor; host updates metadata before processing; owner outlives self.
 * @param brange Finite bend range in semitones, from zero up to but excluding 128.
 * @param scale Pitch representation selector.
 * @param channel Channel from 0 (omni) through 16.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_bendin_init(
    asig_bendin *self,
    double sample_rate,
    int frames,
    const asig_midi_input *midi_input,
    asig_sample brange,
    int scale,
    int channel,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective native server configuration; later changes do not reconfigure self.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; effective configuration is snapshotted without registration.
 * @param midi_input Borrowed valid host descriptor; host updates metadata before processing; owner outlives self.
 * @param brange Finite bend range in semitones, from zero up to but excluding 128.
 * @param scale Pitch representation selector.
 * @param channel Channel from 0 (omni) through 16.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_bendin_init_from_server(
    asig_bendin *self,
    const asig_server *server,
    const asig_midi_input *midi_input,
    asig_sample brange,
    int scale,
    int channel,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation; only explicitly configured native callbacks are invoked.
 * @param self Initialized object with live providers; host serializes all access.
 */
void asig_bendin_process(asig_bendin *self);

/**
 * @brief Unregister and free owned storage; disconnect consumers first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_bendin_destroy(asig_bendin *self);

/**
 * @brief Validate and replace a scalar setting without changing scheduling.
 * @param self Initialized object.
 * @param value Finite bend span in semitones, from zero up to but excluding 128.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the previous setting unchanged.
 */
asig_status asig_bendin_set_brange(asig_bendin *self, asig_sample value);

/**
 * @brief Validate and replace a scalar setting without changing scheduling.
 * @param self Initialized object.
 * @param value Zero for semitones or one for transpose ratios.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the previous setting unchanged.
 */
asig_status asig_bendin_set_scale(asig_bendin *self, int value);

/**
 * @brief Validate and replace a scalar setting without changing scheduling.
 * @param self Initialized object.
 * @param value Channel zero for omni, or a one-based channel from 1 through 16.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the previous setting unchanged.
 */
asig_status asig_bendin_set_channel(asig_bendin *self, int value);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_BENDIN_H
