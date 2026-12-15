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

/** @file attack_detector.h
 * @brief Envelope-rise attack detection with hysteresis and refractory timing.
 */
#ifndef ASIG_ATTACK_DETECTOR_H
#define ASIG_ATTACK_DETECTOR_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Audio signal onset detection.
 *
 * AttackDetector analyses an audio signal in input and output a trigger each time an onset is detected.
 * An onset is a sharp amplitude rising while the signal had previously fall below a minimum threshold.
 * Parameters must be carefully tuned depending on the nature of the analysed signal and the level of the
 * background noise.
 *
 * Keep initialized objects at stable addresses and serialize access. Use setters for controls.
 *
 * Owned detector state. Input is borrowed and must outlive processing.
 */
typedef struct
{
    asig_object base; /**< Owned output, arithmetic and scheduling. */
    const asig_stream *input; /**< Borrowed input with at least base.bufsize samples. */
    asig_sample deltime; /**< Envelope comparison delay in seconds. */
    asig_sample cutoff; /**< Envelope lowpass cutoff in Hz. */
    asig_sample maxthresh; /**< Required envelope rise in dB. */
    asig_sample minthresh; /**< Minimum envelope level in dB. */
    asig_sample reltime; /**< Refractory interval in seconds. */
    asig_sample folfactor; /**< Cached envelope lowpass coefficient. */
    asig_sample follow; /**< Current rectified envelope. */
    asig_sample followdb; /**< Current envelope in dB. */
    asig_sample previous; /**< Delayed envelope in dB. */
    asig_sample *buffer; /**< Owned circular dB history. */
    int memsize; /**< Circular history length in samples. */
    int sampdel; /**< Envelope comparison delay in samples. */
    int incount; /**< Circular history write position. */
    int overminok; /**< Flag indicating the minimum threshold was crossed upward. */
    int belowminok; /**< Flag indicating the envelope has fallen below its threshold. */
    long maxtime; /**< Refractory interval in samples. */
    long timer; /**< Elapsed samples since the last detection. */
} asig_attack_detector;

/** @brief Initialize inactive, unregistered state with default controls.
 * Defaults: delay 0.005 s, cutoff 10 Hz, rise 3 dB, floor -30 dB, release 0.1 s.
 * Destroy before reinitializing. Input and allocator context remain caller-owned.
 * @param self Fresh storage; failed initialization remains safe to destroy.
 * @param sample_rate Finite positive sample rate in Hz, yielding a representable history and release interval.
 * @param frames Positive block size in samples.
 * @param input Borrowed initialized input providing at least frames samples.
 * @param allocator Copied allocator callbacks, or NULL for the default allocator.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid configuration, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_attack_detector_init(
    asig_attack_detector *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
);

/** @brief Initialize with a snapshot of the server's effective rate and block size.
 * Does not register the stream. Ownership, defaults and failure behavior match the explicit initializer.
 * @param self Fresh storage.
 * @param server Initialized server whose effective configuration is valid.
 * @param input Borrowed input with at least the effective block size in samples.
 * @param allocator Copied allocator callbacks, or NULL for defaults; context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_attack_detector_init_from_server(
    asig_attack_detector *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
);

/** @brief Unregister, free owned storage and zero state; repeated calls are safe.
 * @param self Initialized, zeroed or failed initialization state; NULL is allowed. Disconnect consumers first.
 */
void asig_attack_detector_destroy(asig_attack_detector *self);

/** @brief Replace the borrowed input without resetting history; failure leaves the input unchanged.
 * @param self Initialized detector.
 * @param input Initialized stream providing at least base.bufsize samples, disjoint from output; keep alive.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT for invalid or aliased input.
 */
asig_status asig_attack_detector_set_input(asig_attack_detector *self, const asig_stream *input);

/** @brief Set the comparison delay in seconds, clamped to [0.001, 0.05] without resetting history.
 * @param self Initialized detector.
 * @param value Finite, sample-representable control value; release sample count must fit long.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT with previous state preserved.
 */
asig_status asig_attack_detector_set_deltime(asig_attack_detector *self, double value);

/** @brief Set the envelope lowpass cutoff in Hz, clamped to [1, 1000] without resetting history.
 * @param self Initialized detector.
 * @param value Finite, sample-representable control value; release sample count must fit long.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT with previous state preserved.
 */
asig_status asig_attack_detector_set_cutoff(asig_attack_detector *self, double value);

/** @brief Set the rise threshold in dB, clamped to [0, 18] without resetting history.
 * @param self Initialized detector.
 * @param value Finite, sample-representable control value; release sample count must fit long.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT with previous state preserved.
 */
asig_status asig_attack_detector_set_maxthresh(asig_attack_detector *self, double value);

/** @brief Set the hysteresis floor in dB, clamped to [-90, 0] without resetting history.
 * @param self Initialized detector.
 * @param value Finite, sample-representable control value; release sample count must fit long.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT with previous state preserved.
 */
asig_status asig_attack_detector_set_minthresh(asig_attack_detector *self, double value);

/** @brief Set the refractory interval in seconds, clamped to at least 0.001 without resetting history.
 * @param self Initialized detector.
 * @param value Finite, sample-representable control value; release sample count must fit long.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT with previous state preserved.
 */
asig_status asig_attack_detector_set_reltime(asig_attack_detector *self, double value);

/** @brief Arm detection immediately, preserving envelope and history.
 * @param self Initialized detector. The next qualifying rise can trigger without waiting for release.
 */
void asig_attack_detector_ready(asig_attack_detector *self);

/** @brief Generate exactly base.bufsize samples and apply shared output arithmetic, without allocation.
 * Runs regardless of stream activity. Output is a pulse of one on each detected rise, otherwise zero.
 * @param self Initialized detector with valid borrowed input. Serialize processing and setters.
 */
void asig_attack_detector_process(asig_attack_detector *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_ATTACK_DETECTOR_H
