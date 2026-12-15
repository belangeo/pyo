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

/** @file snap.h
 * @brief Native Snap processing.
 */
#ifndef ASIG_SNAP_H
#define ASIG_SNAP_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Snap input values on a user's defined midi scale.
 *
 * Snap takes an audio input of floating-point values from 0 to 127 and output the nearest value in the
 * `choice` parameter. `choice` can be defined on any number of octaves and the real snapping values will
 * be automatically expended. The object will take care of the input octave range. According to `scale`
 * parameter, output can be in midi notes, hertz or transposition factor (centralkey = 60).
 *
 * Choices are copied during configuration. The last entry determines a period of at least twelve semitones. Input
 * changes within 0.001 retain the cached output; changing choices or scale does not invalidate it. Nonfinite or
 * out-of-int-range inputs retain output; extreme positive pitches use bounded remainder reduction. Output pitch
 * conversion saturates integer overflow.
 * Initialize before use, retain connected providers, and serialize edits with rendering.
 *
 * Owns Snap processing state and buffers.
 */
typedef struct asig_snap
{
    asig_object base; /**< Owned scheduling, arithmetic and output storage. */
    const asig_stream *input_stream; /**< Borrowed input; provider must outlive its connection. */
    int scale; /**< Output scale: MIDI (0), Hz (1), or ratio relative to MIDI 60 (2). */
    int choice_count; /**< Number of owned finite choices; zero until configured. */
    int high_bound; /**< Positive repetition period in MIDI semitones, a multiple of twelve. */
    asig_sample *choice; /**< Owned copied pitch pool; setters replace storage outside rendering. */
    asig_sample value; /**< Held output, initially zero. */
    asig_sample last_input; /**< Last converted input pitch, initially zero. */
    void (*process)(struct asig_snap *self); /**< Cached numerical kernel. */
} asig_snap;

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
asig_status asig_snap_init(asig_snap *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Snapshot effective server configuration without registering the stream.
 * @param self Uninitialized or destroyed object; failed initialization is safe to destroy.
 * @param server Initialized borrowed server; effective rate/block length are copied.
 * @param allocator Copied callbacks or NULL for default; context remains host-owned and must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_snap_init_from_server(asig_snap *self, const asig_server *server, const asig_allocator *allocator);

/**
 * @brief Unregister and release owned buffers, leaving borrowed providers untouched.
 * @param self Initialized, zero-initialized or destroyed object; NULL is accepted.
 */
void asig_snap_destroy(asig_snap *self);

/**
 * @brief Process the configured output block without allocating.
 * Uses cached numerical and output-arithmetic dispatch; no host callbacks are invoked.
 * @param self Initialized processor with live compatible providers; serialize access with edits.
 */
void asig_snap_process(asig_snap *self);

/**
 * @brief Replace the input control or connection without resetting history.
 * @param self Initialized processor with serialized access.
 * @param value Ignored for a required stream.
 * @param source Required borrowed stream of at least base.bufsize samples; retain its provider until replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current configuration.
 */
asig_status asig_snap_set_input(asig_snap *self, double value, const asig_stream *source);

/**
 * @brief Copy a nonempty pitch-class pool without resetting the held value.
 * @param self Initialized object; serialize edits with processing.
 * @param values Borrowed finite choices, copied during this call. The last entry sets the repetition period.
 * @param count Positive count no greater than INT_MAX; allocation size must be representable.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure preserves choices.
 */
asig_status asig_snap_set_choice(asig_snap *self, const asig_sample *values, size_t count);

/**
 * @brief Select cached numerical dispatch while retaining previous samples/state.
 * @param self Initialized processor with serialized access.
 * @param mode Zero MIDI, one Hz, two transposition ratio.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current configuration.
 */
asig_status asig_snap_set_scale(asig_snap *self, int mode);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_SNAP_H
