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

/** @file trig_burster.h
 * @brief Retriggerable geometric burst producer with five component planes.
 */
#ifndef ASIG_TRIG_BURSTER_H
#define ASIG_TRIG_BURSTER_H

#include "multi_output.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Generates a time/amplitude expandable trigger pattern.
 *
 * A trigger is an audio signal with a value of 1 surrounded by 0s.
 *
 * When TrigBurst receives a trigger in its `input` argument, it starts to output `count` triggers with a
 * variable delay between each trigger of the pattern. If `expand` is less than 1.0, the delay becomes
 * shorter, if it is greater than 1.0, the delay becomes longer.
 *
 * Keep initialized storage stable and serialize edits, processing and destruction. Borrowed source and RNG
 * owners outlive their connections. Processing allocates nothing and calls no host callbacks.
 * Only exact-one input samples retrigger. Retriggering restarts the single burst and latches settings,
 * retaining round-robin voice position and auxiliary holds. End pulses mark the penultimate event; a
 * one-event burst has no end pulse. Initial finite scalar values are used directly; setters clamp time
 * to 0.01 seconds and interval/amplitude ratios to 0.1. Stopping retains burst progress and raw components.
 *
 * Retriggerable geometric burst producer with five component planes.
 */
typedef struct asig_trig_burster
{
    asig_multi_output base; /**< Owned configuration, scheduling and output storage. */
    const asig_stream *input_stream; /**< Borrowed exact-one trigger source; owner outlives connection. */
    void (*kernel)(struct asig_trig_burster *self); /**< Cached numerical kernel. */
    int poly; /**< Fixed positive round-robin voice count. */
    int voice_count; /**< Next round-robin voice index. */
    asig_sample time; /**< Native processing state or owned workspace. */
    asig_sample a_time; /**< Latched burst base interval in seconds. */
    int count; /**< Requested positive burst event count. */
    int a_count; /**< Latched positive burst event count. */
    asig_sample expand; /**< Requested interval ratio. */
    asig_sample a_expand; /**< Latched interval ratio. */
    asig_sample ampfade; /**< Requested amplitude ratio. */
    asig_sample a_ampfade; /**< Latched amplitude ratio. */
    int flag; /**< Nonzero while a burst is active. */
    double sample_to_sec; /**< Fixed processing sample period in seconds. */
    double current_time; /**< Persistent elapsed clock in seconds. */
    double target_time; /**< Latched next burst event interval in seconds. */
    int current_count; /**< Next geometric event exponent/index. */
    int *current_tap; /**< Owned poly-element held tap-index array. */
    asig_sample *current_amp; /**< Owned poly-element held amplitude array. */
    asig_sample *current_dur; /**< Owned poly-element held duration array in seconds. */
    asig_sample *buffer_streams; /**< Pulse-plane alias into owned base.samples; poly channel-major blocks. */
    asig_sample *tap_buffer_streams; /**< Held tap-index plane alias into base.samples; channel-major blocks. */
    asig_sample *amp_buffer_streams; /**< Held amplitude plane alias into base.samples; channel-major blocks. */
    asig_sample *dur_buffer_streams; /**< Held duration-in-seconds plane alias into base.samples; channel-major blocks. */
    asig_sample *end_buffer_streams; /**< End-pulse plane alias into base.samples; channel-major blocks. */
} asig_trig_burster;

/**
 * @brief Initialize inactive, unregistered native storage; configuration remains fixed.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocation products must fit size_t.
 * @param poly Positive voice count; poly * frames and all plane allocation products must fit int/size_t.
 * @param input Borrowed trigger stream with at least frames samples; only exact ones retrigger.
 * @param time Finite initial base interval in seconds; initial values are not clamped.
 * @param count Positive number of burst events.
 * @param expand Finite initial interval ratio; initial values are not clamped.
 * @param ampfade Finite initial amplitude ratio; initial values are not clamped.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_trig_burster_init(
    asig_trig_burster *self,
    double sample_rate,
    int frames,
    int poly,
    const asig_stream *input,
    asig_sample time,
    int count,
    asig_sample expand,
    asig_sample ampfade,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registering outputs.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param server Initialized server; effective rate/block length are snapshotted and later changes do not reconfigure self.
 * @param poly Positive voice count; poly * frames and all plane allocation products must fit int/size_t.
 * @param input Borrowed trigger stream with at least frames samples; only exact ones retrigger.
 * @param time Finite initial base interval in seconds; initial values are not clamped.
 * @param count Positive number of burst events.
 * @param expand Finite initial interval ratio; initial values are not clamped.
 * @param ampfade Finite initial amplitude ratio; initial values are not clamped.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_trig_burster_init_from_server(
    asig_trig_burster *self,
    const asig_server *server,
    int poly,
    const asig_stream *input,
    asig_sample time,
    int count,
    asig_sample expand,
    asig_sample ampfade,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation or host callbacks; component views do not advance the producer.
 * @param self Initialized object with live providers; serialize all access.
 */
void asig_trig_burster_process(asig_trig_burster *self);

/**
 * @brief Unregister and free owned storage; disconnect borrowed output consumers first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_trig_burster_destroy(asig_trig_burster *self);

/**
 * @brief Borrow a stable raw component block without processing or consuming events.
 * @param self Initialized producer, or NULL; keep alive until every consumer disconnects.
 * @param component Zero for pulses; 1 tap, 2 amplitude, 3 duration in seconds, 4 end pulse.
 * @param channel Voice index from zero through poly - 1.
 * @return Borrowed descriptor, or NULL for invalid object/component/channel; descriptors remain stable until destruction.
 */
const asig_stream * asig_trig_burster_get_output(const asig_trig_burster *self, int component, int channel);

/**
 * @brief Replace a scalar burst parameter without changing an active burst.
 * @param self Initialized producer; changes latch on the next exact-one trigger.
 * @param value Requested finite interval in seconds, clamped to 0.01.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid updates preserve state.
 */
asig_status asig_trig_burster_set_time(asig_trig_burster *self, asig_sample value);

/**
 * @brief Replace a scalar burst parameter without changing an active burst.
 * @param self Initialized producer; changes latch on the next exact-one trigger.
 * @param value Requested event count, clamped to at least one.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid updates preserve state.
 */
asig_status asig_trig_burster_set_count(asig_trig_burster *self, int value);

/**
 * @brief Replace a scalar burst parameter without changing an active burst.
 * @param self Initialized producer; changes latch on the next exact-one trigger.
 * @param value Requested finite geometric ratio, clamped to 0.1.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid updates preserve state.
 */
asig_status asig_trig_burster_set_expand(asig_trig_burster *self, asig_sample value);

/**
 * @brief Replace a scalar burst parameter without changing an active burst.
 * @param self Initialized producer; changes latch on the next exact-one trigger.
 * @param value Requested finite geometric ratio, clamped to 0.1.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid updates preserve state.
 */
asig_status asig_trig_burster_set_ampfade(asig_trig_burster *self, asig_sample value);

/**
 * @brief Replace the trigger source without restarting an active burst.
 * @param self Initialized producer.
 * @param input Borrowed stream with at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_trig_burster_set_input(asig_trig_burster *self, const asig_stream *input);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_TRIG_BURSTER_H
