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

/** @file trig.h
 * @brief Armed single pulse at sample zero with native arithmetic.
 */
#ifndef ASIG_TRIG_H
#define ASIG_TRIG_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Sends one trigger.
 *
 * Armed single pulse at sample zero with native arithmetic.
 *
 * A trigger is an audio signal with a value of 1 surrounded by 0s.
 *
 * Call asig_trig_arm() to send a trigger on the next processing call.
 *
 * Keep initialized storage stable and serialize edits, processing and destruction. Borrowed source and RNG
 * owners outlive their connections. Processing allocates nothing and calls no host callbacks.
 * Initialization arms a pulse but leaves scheduling inactive. Arming emits one at sample zero of the
 * next active block. Only sample zero is refreshed; other output samples retain prior arithmetic results.
 * Scalar/audio arithmetic therefore runs on that retained block on every callback. Stop clears the output
 * through normal base scheduling; play must be paired with arm to request another pulse.
 */
typedef struct asig_trig
{
    asig_object base; /**< Owned configuration, scheduling and output storage. */
    int flag; /**< Nonzero arms one pulse at sample zero of the next active block. */
} asig_trig;

/**
 * @brief Initialize inactive, unregistered native storage; configuration remains fixed.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocation products must fit size_t.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_trig_init(asig_trig *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Snapshot effective server configuration without registering outputs.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param server Initialized server; effective rate/block length are snapshotted and later changes do not reconfigure self.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_trig_init_from_server(asig_trig *self, const asig_server *server, const asig_allocator *allocator);

/**
 * @brief Render one block without allocation or host callbacks; component views do not advance the producer.
 * @param self Initialized object with live providers; serialize all access.
 */
void asig_trig_process(asig_trig *self);

/**
 * @brief Unregister and free owned storage; disconnect borrowed output consumers first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_trig_destroy(asig_trig *self);

/**
 * @brief Arm one pulse for sample zero of the next active block; repeated arming coalesces.
 * @param self Initialized trigger. Call base play separately to schedule it.
 */
void asig_trig_arm(asig_trig *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_TRIG_H
