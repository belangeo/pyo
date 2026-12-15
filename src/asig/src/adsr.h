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

/**
 * @file adsr.h
 * @brief Attack/decay/sustain/release envelope with manual release and a raw completion stream.
 */
#ifndef ASIG_ADSR_H
#define ASIG_ADSR_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Forward declaration of the envelope processor. */
typedef struct asig_adsr asig_adsr;

/**
 * @brief Attack - Decay - Sustain - Release envelope generator.
 *
 * Calculates the classical ADSR envelope using linear segments. Duration can be set to 0 to give an
 * infinite sustain. In this case, asig_adsr_stop() calls the envelope release part.
 *
 * The host starts the envelope; initialization does not start it.
 *
 * Do not move initialized objects. Hosts serialize all access. Arithmetic source streams are borrowed
 * and must outlive their connections. Raw completion pulses are independent of audio arithmetic; use
 * asig_output views for separately scheduled consumers and retain this producer until they disconnect.
 *
 * Owned envelope, scheduling, and stable raw completion descriptor.
 */
struct asig_adsr
{
    asig_object base; /**< Owned output, scheduling, arithmetic, and fixed processing configuration. */
    int fade_mode; /**< Zero attacks/holds; one releases in manual mode. */
    int ended; /**< Completion already emitted for the current envelope. */
    asig_sample top_value; /**< Unshaped envelope value latched during manual attack/hold. */
    asig_sample attack; /**< Attack time in seconds. */
    asig_sample decay; /**< Decay time in seconds. */
    asig_sample sustain; /**< Sustain amplitude in [0, 1]. */
    asig_sample release; /**< Release time in seconds. */
    asig_sample duration; /**< Envelope duration in seconds; zero selects manual release on mode refresh. */
    asig_sample exp; /**< Positive shaping exponent, applied only to audio output. */
    asig_sample offset; /**< Unshaped envelope value latched on retrigger. */
    asig_sample current_val; /**< Last unshaped envelope value, retained after stop for retriggering. */
    double current_time; /**< Envelope phase time in seconds, advanced by narrowed sample_to_sec. */
    asig_sample sample_to_sec; /**< Sample-precision reciprocal sample rate in seconds. */
    asig_sample *triggers; /**< Owned raw completion block, unaffected by exponent or arithmetic. */
    asig_stream completion; /**< Stable nonscheduled descriptor borrowing the completion block. */
    void (*kernel)(asig_adsr *self); /**< Cached automatic/manual envelope kernel. */
};

/**
 * @brief Initialize an inactive, unregistered envelope with zero output, completion, and history.
 *
 * Defaults are attack 0.01 s, decay 0.05 s, sustain 0.707, release 0.1 s, duration 0, exponent 1,
 * multiplier 1, and offset 0.
 * Time parameters narrow to sample precision; the running clock is double precision and advances by the
 * sample-precision reciprocal sample rate. Duration 0 selects a manual sustain until stop starts release.
 * Other durations select automatic release. Comparisons and exponentiation retain C floating-point behavior.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive processing block length in samples.
 * @param allocator Callbacks to copy, or NULL for standard allocation; context must outlive the object.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_adsr_init(asig_adsr *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Initialize from a snapshot of effective server configuration without registering.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server whose effective rate and block length are copied.
 * @param allocator Callbacks to copy, or NULL for standard allocation.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_adsr_init_from_server(asig_adsr *self, const asig_server *server, const asig_allocator *allocator);

/**
 * @brief Generate one complete envelope/completion block and apply output arithmetic without allocating.
 *
 * Completion emits once when the ordered stage comparisons pass the endpoint. Automatic mode checks
 * attack and decay before duration completion; overlapping stage times retain that order. Internal stopping may
 * occur on a later block; arithmetic still runs after an internal stop clears the audio block. Each processed
 * block clears old completion samples. A pulse emitted during a block that deactivates the stream remains
 * readable while inactive until another processing call or abort replaces it. Direct calls ignore activity
 * and may continue the clock.
 * @param self Initialized envelope with live borrowed arithmetic sources.
 */
void asig_adsr_process(asig_adsr *self);

/**
 * @brief Refresh cached manual/automatic dispatch from the current duration without changing other state.
 * @param self Initialized envelope, or NULL. Hosts call this after changing output arithmetic when matching
 *     mode refresh behavior; duration setters alone preserve the previous cached mode.
 */
void asig_adsr_refresh_mode(asig_adsr *self);

/**
 * @brief Reset envelope time and latch current_val as the next attack offset without changing scheduling.
 * @param self Initialized envelope, or NULL. Clears ended/fade_mode and refreshes dispatch; preserves
 *     current output and completion buffers, stream wait/duration counters, and top_value.
 */
void asig_adsr_retrigger(asig_adsr *self);

/**
 * @brief Retrigger and activate immediately without routing audio.
 * @param self Initialized envelope, or NULL. Starts immediately, clears stream wait/duration limits, and
 *     preserves the shared buffer_count counter.
 *     Use retrigger with asig_stream_start for delayed starts or a finite scheduled duration.
 */
void asig_adsr_play(asig_adsr *self);

/**
 * @brief Start manual release, or abort immediately when the current envelope duration is nonzero.
 * @param self Initialized envelope, or NULL. Manual release resets current_time without activating an
 *     inactive stream or changing its counters. Registered stream duration expiry calls this function.
 */
void asig_adsr_stop(asig_adsr *self);

/**
 * @brief Deactivate routing/processing and clear audio/completion without changing envelope history.
 * @param self Initialized envelope, or NULL. Preserves current_val, phase time, and stream scheduling
 *     counters; consumers may still read the stable zeroed raw completion descriptor.
 */
void asig_adsr_abort(asig_adsr *self);

/**
 * @brief Borrow raw completion without advancing the envelope.
 * @param self Initialized envelope, or NULL.
 * @return Stable descriptor, or NULL for invalid storage. Keep the envelope alive until all readers
 *     disconnect. Retrigger preserves existing pulses until processing or abort clears them.
 */
const asig_stream *asig_adsr_get_trigger(const asig_adsr *self);

/**
 * @brief Unregister and release owned audio/completion storage; consumers must disconnect first.
 * @param self Initialized, zero-initialized, or failed-initialization storage; NULL is accepted.
 */
void asig_adsr_destroy(asig_adsr *self);

/**
 * @brief Set attack without resetting the clock, history, scheduling, or cached envelope mode.
 * @param self Initialized envelope.
 * @param value Attack time in seconds, narrowed then raised to 0.000001 s when smaller.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT for invalid storage; failure preserves state.
 */
asig_status asig_adsr_set_attack(asig_adsr *self, double value);

/**
 * @brief Set decay without resetting the clock, history, scheduling, or cached envelope mode.
 * @param self Initialized envelope.
 * @param value Decay time in seconds, narrowed then raised to 0.000001 s when smaller.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT for invalid storage; failure preserves state.
 */
asig_status asig_adsr_set_decay(asig_adsr *self, double value);

/**
 * @brief Set sustain without resetting the clock, history, scheduling, or cached envelope mode.
 * @param self Initialized envelope.
 * @param value Sustain amplitude, narrowed and clamped to [0, 1]; NaN follows floating-point comparisons.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT for invalid storage; failure preserves state.
 */
asig_status asig_adsr_set_sustain(asig_adsr *self, double value);

/**
 * @brief Set release without resetting the clock, history, scheduling, or cached envelope mode.
 * @param self Initialized envelope.
 * @param value Release time in seconds, narrowed then raised to 0.000001 s when smaller.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT for invalid storage; failure preserves state.
 */
asig_status asig_adsr_set_release(asig_adsr *self, double value);

/**
 * @brief Set dur without resetting the clock, history, scheduling, or cached envelope mode.
 * @param self Initialized envelope.
 * @param value Duration in seconds, narrowed without clamping; zero selects manual release after a mode refresh.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT for invalid storage; failure preserves state.
 */
asig_status asig_adsr_set_dur(asig_adsr *self, double value);

/**
 * @brief Set exp without resetting the clock, history, scheduling, or cached envelope mode.
 * @param self Initialized envelope.
 * @param value Shaping exponent, narrowed to sample precision; only positive values replace the current exponent.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT for invalid storage. Nonpositive or NaN values leave
 *     the current exponent unchanged and return ASIG_OK.
 */
asig_status asig_adsr_set_exp(asig_adsr *self, double value);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_ADSR_H
