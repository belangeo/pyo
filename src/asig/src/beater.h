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

/** @file beater.h
 * @brief Probabilistic rhythm producer with tap, amplitude, duration and end planes.
 */
#ifndef ASIG_BEATER_H
#define ASIG_BEATER_H

#include "multi_output.h"
#include "server.h"
#include "random.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Generates algorithmic trigger patterns.
 *
 * A trigger is an audio signal with a value of 1 surrounded by 0s.
 *
 * Beat generates measures of length `taps` and uses weight parameters (`w1`, `w2` and `w3`) to compute
 * the chances of a beat to be present in the generated measure.
 *
 * User can store the current pattern in one of the 32 preset slots with asig_beater_store() and recall
 * it later with asig_beater_recall().
 *
 * A preset is a list where the first value is the number of beats in the measure, followed by 1s and 0s.
 * For a 4/4 measure with only down beats:
 *
 * [16, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0]
 *
 * The host starts the Beat; initialization does not start it.
 *
 * Keep initialized storage stable and serialize edits, processing and destruction. Borrowed source and RNG
 * owners outlive their connections. Processing allocates nothing and calls no host callbacks.
 * Components are pulse, tap index, amplitude, duration in seconds and end pulse. Tap/duration writes
 * update only the current voice; amplitude writes update every voice. Other auxiliary samples retain their
 * previous contents. End pulses occur at the penultimate tap. Initial scalar time is 0.125 seconds. Reset
 * retains pending completion stop; restart clears it. Patterns, fills and preset recalls commit at their
 * existing cycle boundaries. Invalid audio time samples hold progress; an invalid first sample skips the
 * block and clears pulse/end planes. Stopping does not clear held raw components.
 *
 * Probabilistic rhythm producer with tap, amplitude, duration and end planes.
 */
typedef struct asig_beater
{
    asig_multi_output base; /**< Owned configuration, scheduling and output storage. */
    void (*kernel)(struct asig_beater *self); /**< Cached numerical kernel. */
    double time; /**< Scalar interval in seconds, initially 0.125. */
    const asig_stream *time_stream; /**< Optional borrowed audio-rate control. */
    int poly; /**< Fixed positive round-robin voice count. */
    int voice_count; /**< Next round-robin voice index. */
    int taps; /**< Requested pattern length from 1 through 64. */
    int last_taps; /**< Active generated pattern length. */
    int tap_count; /**< Next tap index within the active pattern. */
    int current_tap; /**< Most recently triggered tap index. */
    int weight1; /**< Requested integer probability threshold. */
    int last_weight1; /**< Last generated integer probability threshold. */
    int weight2; /**< Requested integer probability threshold. */
    int last_weight2; /**< Last generated integer probability threshold. */
    int weight3; /**< Requested integer probability threshold. */
    int last_weight3; /**< Last generated integer probability threshold. */
    int new_flag; /**< Deferred random pattern regeneration request. */
    int fill_start; /**< Deferred one-cycle fill request. */
    int fill_end; /**< Saved pattern must be restored after the fill cycle. */
    int sequence[64]; /**< Active pattern trigger flags; only exact one emits a pulse. */
    int tmp_sequence[64]; /**< Pattern saved while a fill is playing. */
    int tap_list[64]; /**< Indices of active pattern taps. */
    int tap_length; /**< Number of active taps in tap_list. */
    int tap_prob[64]; /**< Unclipped integer probability thresholds for each pattern tap. */
    int preset[32][65]; /**< 32 slots, each with a tap count followed by up to 64 pattern values. */
    int pre_call; /**< Deferred preset index, or minus one when no recall is pending. */
    asig_sample durations[64]; /**< Per-tap durations in seconds, retaining the 0.005-second subtraction. */
    asig_sample tmp_durations[64]; /**< Durations saved while a fill is playing, in seconds. */
    asig_sample accent_table[64]; /**< Per-tap random accent amplitudes. */
    asig_sample tmp_accent_table[64]; /**< Accent amplitudes saved while a fill is playing. */
    asig_sample tap_dur; /**< Sample-precision base tap interval in seconds. */
    double sample_to_sec; /**< Fixed processing sample period in seconds. */
    double current_time; /**< Persistent elapsed clock in seconds. */
    int onlyonce; /**< Nonzero requests one cycle followed by deferred stopping. */
    int to_stop; /**< Nonzero stops the producer at its next callback. */
    asig_sample *buffer_streams; /**< Pulse-plane alias into owned base.samples; poly channel-major blocks. */
    asig_sample *tap_buffer_streams; /**< Held tap-index plane alias into base.samples; channel-major blocks. */
    asig_sample *amp_buffer_streams; /**< Held amplitude plane alias into base.samples; channel-major blocks. */
    asig_sample *dur_buffer_streams; /**< Held duration-in-seconds plane alias into base.samples; channel-major blocks. */
    asig_sample *end_buffer_streams; /**< End-pulse plane alias into base.samples; channel-major blocks. */
    asig_sample *amplitudes; /**< Owned poly-element held amplitude array. */
    uint32_t random_seed; /**< Private fallback RNG state. */
    uint32_t *random_state; /**< Borrowed shared state or private fallback. */
} asig_beater;

/**
 * @brief Initialize inactive, unregistered native storage; configuration remains fixed.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocation products must fit size_t.
 * @param poly Positive voice count; poly * frames and all plane allocation products must fit int/size_t.
 * @param taps Pattern length from 1 through 64.
 * @param weight1 Strong-beat probability threshold, at most INT_MAX - 20.
 * @param weight2 Medium-beat probability threshold, at most INT_MAX - 20.
 * @param weight3 Weak-beat probability threshold, at most INT_MAX - 20.
 * @param random_state Borrowed initialized shared RNG state, or NULL for private state seeded with one; serialize draws.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_beater_init(
    asig_beater *self,
    double sample_rate,
    int frames,
    int poly,
    int taps,
    int weight1,
    int weight2,
    int weight3,
    uint32_t *random_state,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registering outputs.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param server Initialized server; effective rate/block length are snapshotted and later changes do not reconfigure self.
 * @param poly Positive voice count; poly * frames and all plane allocation products must fit int/size_t.
 * @param taps Pattern length from 1 through 64.
 * @param weight1 Strong-beat probability threshold, at most INT_MAX - 20.
 * @param weight2 Medium-beat probability threshold, at most INT_MAX - 20.
 * @param weight3 Weak-beat probability threshold, at most INT_MAX - 20.
 * @param random_state Borrowed initialized shared RNG state, or NULL for private state seeded with one; serialize draws.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_beater_init_from_server(
    asig_beater *self,
    const asig_server *server,
    int poly,
    int taps,
    int weight1,
    int weight2,
    int weight3,
    uint32_t *random_state,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation or host callbacks; component views do not advance the producer.
 * @param self Initialized object with live providers; serialize all access.
 */
void asig_beater_process(asig_beater *self);

/**
 * @brief Unregister and free owned storage; disconnect borrowed output consumers first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_beater_destroy(asig_beater *self);

/**
 * @brief Replace a scalar/audio control transactionally without resetting clock progress.
 * @param self Initialized object.
 * @param value Scalar interval in finite positive seconds; ignored when source is non-NULL.
 * @param source Borrowed block of at least base.bufsize samples, or NULL for scalar mode; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves control and dispatch.
 */
asig_status asig_beater_set_time(asig_beater *self, double value, const asig_stream *source);

/**
 * @brief Borrow a stable raw component block without processing or consuming events.
 * @param self Initialized producer, or NULL; keep alive until every consumer disconnects.
 * @param component Zero for pulses; 1 tap, 2 amplitude, 3 duration in seconds, 4 end pulse.
 * @param channel Voice index from zero through poly - 1.
 * @return Borrowed descriptor, or NULL for invalid object/component/channel; descriptors remain stable until destruction.
 */
const asig_stream * asig_beater_get_output(const asig_beater *self, int component, int channel);

/**
 * @brief Restart cycle counters and round-robin voice position without changing prepared controls or pattern.
 * @param self Initialized producer.
 */
void asig_beater_reset(asig_beater *self);

/**
 * @brief Select cycle completion policy; completion defers stopping until the next producer callback.
 * @param self Initialized producer.
 * @param value Zero to loop, nonzero to request one complete cycle.
 */
void asig_beater_set_onlyonce(asig_beater *self, int value);

/**
 * @brief Connect serialized shared RNG state and regenerate the current pattern immediately.
 * @param self Initialized producer.
 * @param state Borrowed state word, or NULL to reconnect private state; owner outlives connection.
 */
void asig_beater_set_random_state(asig_beater *self, uint32_t *state);

/**
 * @brief Set the requested pattern length, applied at the next regeneration.
 * @param self Initialized producer with live RNG state.
 * @param taps Pattern length from 1 through 64.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid updates preserve state.
 */
asig_status asig_beater_set_taps(asig_beater *self, int taps);

/**
 * @brief Set requested probability thresholds for subsequent regeneration.
 * @param self Initialized producer with live RNG state.
 * @param weight1 Strong-beat threshold, at most INT_MAX - 20.
 * @param weight2 Medium-beat threshold, at most INT_MAX - 20.
 * @param weight3 Weak-beat threshold, at most INT_MAX - 20.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid updates preserve state.
 */
asig_status asig_beater_set_weights(asig_beater *self, int weight1, int weight2, int weight3);

/**
 * @brief Request a newly randomized pattern.
 * @param self Initialized producer with live RNG state.
 * @param now Nonzero regenerates now; zero defers to the cycle boundary.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid updates preserve state.
 */
asig_status asig_beater_new_pattern(asig_beater *self, int now);

/**
 * @brief Request one fill cycle, then restore the saved pattern.
 * @param self Initialized producer with live RNG state.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid updates preserve state.
 */
asig_status asig_beater_fill(asig_beater *self);

/**
 * @brief Copy the current pattern into a preset slot.
 * @param self Initialized producer with live RNG state.
 * @param index Preset slot from zero through 31.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid updates preserve state.
 */
asig_status asig_beater_store(asig_beater *self, int index);

/**
 * @brief Recall a preset now when inactive, or at the next cycle boundary.
 * @param self Initialized producer with live RNG state.
 * @param index Populated preset slot from zero through 31.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid updates preserve state.
 */
asig_status asig_beater_recall(asig_beater *self, int index);

/**
 * @brief Validate and copy preset rows without changing the active pattern.
 * @param self Initialized producer.
 * @param presets Readable count-row array; each row starts with length 1..64 followed by integer values.
 * @param count Row count 0..32; untouched slots remain stored.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves every slot unchanged.
 */
asig_status asig_beater_set_presets(asig_beater *self, const int (*presets)[65], size_t count);

/**
 * @brief Clear deferred completion stop and reset cycle/voice counters for playback.
 * @param self Initialized producer; scheduling is selected separately through base.stream.
 */
void asig_beater_restart(asig_beater *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_BEATER_H
