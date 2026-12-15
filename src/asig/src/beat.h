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

/** @file beat.h
 * @brief Independent Beat component view borrowing a stable producer block.
 */
#ifndef ASIG_BEAT_H
#define ASIG_BEAT_H

#include "output.h"
#include "beater.h"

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
 *
 * Independent Beat component view borrowing a stable producer block.
 */
typedef struct asig_beat
{
    asig_output output; /**< Owned native view, independent arithmetic and scheduling. */
} asig_beat;

/**
 * @brief Initialize an inactive, unregistered component view without advancing its producer.
 * @param self Uninitialized or destroyed view storage; failure is safe to destroy.
 * @param producer Initialized producer; must remain alive until the view disconnects. Configuration is copied.
 * @param channel Voice index from zero through producer poly - 1.
 * @param allocator Callbacks to copy, or NULL for defaults; context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_beat_init(asig_beat *self, const asig_beater *producer, int channel, const asig_allocator *allocator);

/**
 * @brief Copy the component and apply independent arithmetic without allocation or producer advancement.
 * @param self Initialized view with a live producer; serialize all access.
 */
void asig_beat_process(asig_beat *self);

/**
 * @brief Unregister and release the view while leaving its producer unchanged.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_beat_destroy(asig_beat *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_BEAT_H
