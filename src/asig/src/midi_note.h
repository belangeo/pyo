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

/** @file midi_note.h
 * @brief Polyphonic MIDI voice allocation and note-on/off trigger storage.
 */
#ifndef ASIG_MIDI_NOTE_H
#define ASIG_MIDI_NOTE_H

#include "multi_output.h"
#include "server.h"
#include "midi_input.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Polyphonic MIDI voice allocation and note-on/off trigger storage.
 * Keep initialized storage stable and serialize edits, processing and destruction. Borrowed input, provider and callback
 * owners outlive their connections. Processing allocates nothing and calls no host callbacks.
 * Voice records hold final block pitch, velocity and position; raw note-on/off descriptors preserve
 * every emitted trigger. Process the allocator before its views. Allocation starts after voice zero and
 * matches repeated pitches across channels in omni mode. Injected notes precede host events. The injected
 * queue resets its count after every 64th enqueue. Pitch bounds may disable the range when reversed and
 * do not recenter central_key. Hold modes 0..4 select normal, toggle, full-velocity toggle, single-key
 * toggle and full-velocity single-key toggle behavior. Raw components remain held when scheduling stops.
 */
typedef struct asig_midi_note
{
    asig_multi_output base; /**< Owned scheduling, fixed configuration and output storage. */
    const asig_midi_input *midi_input; /**< Borrowed published host MIDI block. */
    int *note_buf; /**< Owned voices-by-three pitch, velocity and sample-position records. */
    int voices; /**< Fixed positive note voice count. */
    int voice_count; /**< Current round-robin allocation position, initially zero. */
    int scale; /**< Pitch representation selector; replace through set_scale. */
    int first; /**< Lowest accepted pitch, from zero through 127. */
    int last; /**< Highest accepted pitch, from zero through 127. */
    int central_key; /**< Transpose reference pitch; range edits do not recenter it. */
    int channel; /**< MIDI channel: zero for omni, otherwise 1 through 16. */
    int stealing; /**< Nonzero steals the next round-robin voice. */
    int hold_mode; /**< Gate policy: normal, toggle, full-velocity toggle, single-key toggle, or full-velocity single-key toggle. */
    int first_velocity; /**< Lower accepted nonzero velocity; ordered with last_velocity. */
    int last_velocity; /**< Upper accepted nonzero velocity; ordered with first_velocity. */
    asig_midi_message midi_events[64]; /**< Owned fixed timestamp-zero injected-note slots. */
    int event_count; /**< Queued count from zero through 63; every 64th enqueue resets it to zero. */
    asig_sample *trigger_streams; /**< Alias into owned base.samples; note-on/off blocks are interleaved per voice. */
} asig_midi_note;

/**
 * @brief Initialize inactive, unregistered storage with configured initial held values.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocation products must fit size_t.
 * @param midi_input Borrowed valid host descriptor; host updates metadata before processing; owner outlives self.
 * @param voices Positive allocated note voice count.
 * @param scale Pitch representation selector.
 * @param first Lowest accepted MIDI pitch, from 0 through 127.
 * @param last Highest accepted MIDI pitch, from 0 through 127.
 * @param channel Channel from 0 (omni) through 16.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_midi_note_init(
    asig_midi_note *self,
    double sample_rate,
    int frames,
    const asig_midi_input *midi_input,
    int voices,
    int scale,
    int first,
    int last,
    int channel,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective native server configuration; later changes do not reconfigure self.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; effective configuration is snapshotted without registration.
 * @param midi_input Borrowed valid host descriptor; host updates metadata before processing; owner outlives self.
 * @param voices Positive allocated note voice count.
 * @param scale Pitch representation selector.
 * @param first Lowest accepted MIDI pitch, from 0 through 127.
 * @param last Highest accepted MIDI pitch, from 0 through 127.
 * @param channel Channel from 0 (omni) through 16.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_midi_note_init_from_server(
    asig_midi_note *self,
    const asig_server *server,
    const asig_midi_input *midi_input,
    int voices,
    int scale,
    int first,
    int last,
    int channel,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation; only explicitly configured native callbacks are invoked.
 * @param self Initialized object with live providers; host serializes all access.
 */
void asig_midi_note_process(asig_midi_note *self);

/**
 * @brief Unregister and free owned storage; disconnect consumers first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_midi_note_destroy(asig_midi_note *self);

/**
 * @brief Release allocated voices using initialized per-voice host timestamp slots, or timestamp zero when absent.
 * @param self Initialized allocator with a published host input.
 * @param current_pitch Pitch to retain, or minus one to release every voice.
 */
void asig_midi_note_all_notes_off(asig_midi_note *self, int current_pitch);

/**
 * @brief Read the final note state and transition position without advancing allocation.
 * @param self Initialized allocator with a valid voice.
 * @param voice Voice index from zero through voices - 1.
 * @param which Zero for pitch, one for velocity.
 * @param position Writable output for the last note transition sample index, or NULL.
 * @return Pitch in the selected scale, velocity normalized by 127, or minus one for invalid/inactive pitch.
 */
asig_sample asig_midi_note_get_value(const asig_midi_note *self, int voice, int which, int *position);

/**
 * @brief Queue a timestamp-zero note; every 64th enqueue resets the pending count to zero.
 * @param self Initialized allocator.
 * @param pitch MIDI pitch from zero through 127.
 * @param velocity MIDI velocity from zero through 127; zero denotes release.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; malformed input leaves queued events unchanged.
 */
asig_status asig_midi_note_add_event(asig_midi_note *self, int pitch, int velocity);

/**
 * @brief Borrow a stable raw trigger descriptor; keep the producer alive until consumers disconnect.
 * @param self Initialized producer, or NULL.
 * @param voice Voice index from zero through voices - 1.
 * @param mode Zero for note-on, one for note-off.
 * @return Borrowed descriptor, or NULL for invalid producer/index/mode.
 */
const asig_stream * asig_midi_note_get_trigger(const asig_midi_note *self, int voice, int mode);

/**
 * @brief Validate and replace a scalar setting without changing scheduling.
 * @param self Initialized object.
 * @param value Zero for MIDI pitch, one for Hz, or two for transpose ratio.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the previous setting unchanged.
 */
asig_status asig_midi_note_set_scale(asig_midi_note *self, int value);

/**
 * @brief Validate and replace a scalar setting without changing scheduling.
 * @param self Initialized object.
 * @param value Lowest accepted pitch, from zero through 127.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the previous setting unchanged.
 */
asig_status asig_midi_note_set_first(asig_midi_note *self, int value);

/**
 * @brief Validate and replace a scalar setting without changing scheduling.
 * @param self Initialized object.
 * @param value Highest accepted pitch, from zero through 127.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the previous setting unchanged.
 */
asig_status asig_midi_note_set_last(asig_midi_note *self, int value);

/**
 * @brief Validate and replace a scalar setting without changing scheduling.
 * @param self Initialized object.
 * @param value Channel zero for omni, or a one-based channel from 1 through 16.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the previous setting unchanged.
 */
asig_status asig_midi_note_set_channel(asig_midi_note *self, int value);

/**
 * @brief Validate and replace a scalar setting without changing scheduling.
 * @param self Initialized object.
 * @param value Pitch within the current inclusive first/last bounds.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the previous setting unchanged.
 */
asig_status asig_midi_note_set_central_key(asig_midi_note *self, int value);

/**
 * @brief Validate and replace a scalar setting without changing scheduling.
 * @param self Initialized object.
 * @param value Nonzero steals the next round-robin voice.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the previous setting unchanged.
 */
asig_status asig_midi_note_set_stealing(asig_midi_note *self, int value);

/**
 * @brief Validate and replace a scalar setting without changing scheduling.
 * @param self Initialized object.
 * @param value Gate policy: normal, toggle, full-velocity toggle, single-key toggle, or full-velocity single-key toggle.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the previous setting unchanged.
 */
asig_status asig_midi_note_set_holdmode(asig_midi_note *self, int value);

/**
 * @brief Validate and replace a scalar setting without changing scheduling.
 * @param self Initialized object.
 * @param value Velocity from 1 through 127; crossing the other endpoint swaps both endpoints.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the previous setting unchanged.
 */
asig_status asig_midi_note_set_first_velocity(asig_midi_note *self, int value);

/**
 * @brief Validate and replace a scalar setting without changing scheduling.
 * @param self Initialized object.
 * @param value Velocity from 1 through 127; crossing the other endpoint swaps both endpoints.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the previous setting unchanged.
 */
asig_status asig_midi_note_set_last_velocity(asig_midi_note *self, int value);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_MIDI_NOTE_H
