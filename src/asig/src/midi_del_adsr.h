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

/** @file midi_del_adsr.h
 * @brief Gate-driven delayed MIDI ADSR with sample-precision coefficients.
 */
#ifndef ASIG_MIDI_DEL_ADSR_H
#define ASIG_MIDI_DEL_ADSR_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Midi triggered ADSR envelope generator with pre-delay.
 *
 * Gate-driven delayed MIDI ADSR with sample-precision coefficients.
 *
 * Calculates the classical ADSR envelope using linear segments. The envelope starts after `delay`
 * seconds when it receives a positive value in input, this value is used as the peak amplitude of the
 * envelope. The `sustain` parameter is a fraction of the peak value and sets the real sustain value. A 0
 * in input (note off) starts the release part of the envelope.
 *
 * Keep initialized storage stable and serialize edits, processing and destruction. Borrowed input, provider and callback
 * owners outlive their connections. Processing allocates nothing and calls no host callbacks.
 * Finite positive gate samples start a delayed note; zero releases it; negatives retain gate state.
 * A new note starts from the previous scratch value at the same block index. Attack/decay/release clamp
 * to one microsecond and sustain clips to [0,1]. Sustain amplitude and exponent normalization latch
 * at note-on. Stop clears ordinary output while retaining internal envelope state.
 */
typedef struct asig_midi_del_adsr
{
    asig_object base; /**< Owned scheduling, fixed configuration and output storage. */
    int fade_mode; /**< Zero for release/inactive, one for an active gate. */
    int changed; /**< Reserved internal change flag, initially zero. */
    asig_sample top_value; /**< Last active pre-exponent level, latched for release. */
    asig_sample offset_amp; /**< Previous scratch value at the note-on sample index. */
    asig_sample init_amp; /**< Positive gate amplitude latched at note-on. */
    asig_sample sustain_amp; /**< Sustain amplitude latched at note-on. */
    asig_sample delay; /**< Finite signed delay setting in seconds. */
    asig_sample attack; /**< Finite attack time in seconds, clamped to at least 0.000001. */
    asig_sample decay; /**< Finite decay time in seconds, clamped to at least 0.000001. */
    asig_sample sustain; /**< Relative sustain setting, clamped to zero through one. */
    asig_sample release; /**< Finite release time in seconds, clamped to at least 0.000001. */
    asig_sample exp; /**< Finite positive exponent, initially one. */
    asig_sample exp_scale; /**< Exponent normalization latched at note-on. */
    asig_sample inv_attack; /**< Cached reciprocal attack time in inverse seconds. */
    asig_sample init_amp_minus_offset_amp; /**< Cached attack amplitude span. */
    asig_sample inv_decay; /**< Cached reciprocal decay time in inverse seconds. */
    asig_sample delay_plus_attack; /**< Cached delay-plus-attack endpoint in seconds. */
    asig_sample delay_plus_attack_plus_decay; /**< Cached delayed decay endpoint in seconds. */
    asig_sample init_amp_minus_sustain_amp; /**< Cached decay amplitude span. */
    asig_sample inv_release; /**< Cached reciprocal release time in inverse seconds. */
    double current_time; /**< Elapsed envelope clock in double-precision seconds. */
    asig_sample sample_to_sec; /**< Sample-precision seconds per sample. */
    asig_sample *buf; /**< Owned frames-element pre-exponent scratch, retaining the previous block. */
    const asig_stream *input_stream; /**< Borrowed gate/velocity input; provider outlives connection. */
} asig_midi_del_adsr;

/**
 * @brief Initialize inactive, unregistered storage with configured initial held values.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocation products must fit size_t.
 * @param input Borrowed stream with at least frames samples; owner outlives connection.
 * @param delay Finite initial delay in seconds.
 * @param attack Finite attack duration in seconds.
 * @param decay Finite decay duration in seconds.
 * @param sustain Finite relative sustain amplitude.
 * @param release Finite release duration in seconds.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_midi_del_adsr_init(
    asig_midi_del_adsr *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    asig_sample delay,
    asig_sample attack,
    asig_sample decay,
    asig_sample sustain,
    asig_sample release,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective native server configuration; later changes do not reconfigure self.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; effective configuration is snapshotted without registration.
 * @param input Borrowed stream with at least frames samples; owner outlives connection.
 * @param delay Finite initial delay in seconds.
 * @param attack Finite attack duration in seconds.
 * @param decay Finite decay duration in seconds.
 * @param sustain Finite relative sustain amplitude.
 * @param release Finite release duration in seconds.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_midi_del_adsr_init_from_server(
    asig_midi_del_adsr *self,
    const asig_server *server,
    const asig_stream *input,
    asig_sample delay,
    asig_sample attack,
    asig_sample decay,
    asig_sample sustain,
    asig_sample release,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation; only explicitly configured native callbacks are invoked.
 * @param self Initialized object with live providers; host serializes all access.
 */
void asig_midi_del_adsr_process(asig_midi_del_adsr *self);

/**
 * @brief Unregister and free owned storage; disconnect consumers first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_midi_del_adsr_destroy(asig_midi_del_adsr *self);

/**
 * @brief Validate and replace a scalar setting without changing scheduling.
 * @param self Initialized object.
 * @param value Finite signed delay setting in seconds.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the previous setting unchanged.
 */
asig_status asig_midi_del_adsr_set_delay(asig_midi_del_adsr *self, asig_sample value);

/**
 * @brief Validate and replace a scalar setting without changing scheduling.
 * @param self Initialized object.
 * @param value Finite attack time in seconds, clamped to at least 0.000001.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the previous setting unchanged.
 */
asig_status asig_midi_del_adsr_set_attack(asig_midi_del_adsr *self, asig_sample value);

/**
 * @brief Validate and replace a scalar setting without changing scheduling.
 * @param self Initialized object.
 * @param value Finite decay time in seconds, clamped to at least 0.000001.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the previous setting unchanged.
 */
asig_status asig_midi_del_adsr_set_decay(asig_midi_del_adsr *self, asig_sample value);

/**
 * @brief Validate and replace a scalar setting without changing scheduling.
 * @param self Initialized object.
 * @param value Relative sustain setting, clamped to zero through one.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the previous setting unchanged.
 */
asig_status asig_midi_del_adsr_set_sustain(asig_midi_del_adsr *self, asig_sample value);

/**
 * @brief Validate and replace a scalar setting without changing scheduling.
 * @param self Initialized object.
 * @param value Finite release time in seconds, clamped to at least 0.000001.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the previous setting unchanged.
 */
asig_status asig_midi_del_adsr_set_release(asig_midi_del_adsr *self, asig_sample value);

/**
 * @brief Validate and replace a scalar setting without changing scheduling.
 * @param self Initialized object.
 * @param value Finite positive exponent, initially one.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the previous setting unchanged.
 */
asig_status asig_midi_del_adsr_set_exp(asig_midi_del_adsr *self, asig_sample value);

/**
 * @brief Replace the gate input without resetting envelope progress.
 * @param self Initialized envelope.
 * @param input Borrowed readable gate stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_midi_del_adsr_set_input(asig_midi_del_adsr *self, const asig_stream *input);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_MIDI_DEL_ADSR_H
