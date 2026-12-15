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

/** @file sf_marker_shuffle.h
 * @brief Independently scheduled soundfile channel arithmetic view.
 */
#ifndef ASIG_SF_MARKER_SHUFFLE_H
#define ASIG_SF_MARKER_SHUFFLE_H

#include "object.h"
#include "sf_marker_shuffler.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Soundfile player with markers shuffler.
 *
 * Reads audio data from an audio file using one of several available interpolation types. User can alter
 * its pitch with the `speed` control. The object takes care of sampling rate conversion to match the
 * processing sample rate setting.
 *
 * The reading pointer randomly chooses a marker (from the markers chunk in the header of an AIFF or
 * WAVE) as its starting point, and reads the samples until it reaches the following marker. Then, it
 * chooses another marker and reads from the new position and so on...
 *
 * Keep initialized storage stationary and serialize access. The producer outlives the view and is
 * registered before it. Processing copies one channel and applies base arithmetic without advancing
 * the producer, allocating storage or invoking host callbacks. Views schedule independently.
 *
 * Owned channel output borrowing a stable raw producer descriptor.
 */
typedef struct
{
    asig_object base; /**< Owned output, scheduling and arithmetic. */
    const asig_stream *source; /**< Borrowed raw channel descriptor. */
} asig_sf_marker_shuffle;

/**
 * @brief Initialize an inactive, unregistered channel view with identity arithmetic.
 * @param self Uninitialized/destroyed storage for init; initialized live storage for process; initialized, zeroed or NULL for destroy. Init failure leaves storage destroyable.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length no greater than the producer raw channel block length.
 * @param producer Initialized producer whose descriptor and sample storage outlive this view.
 * @param channel Raw channel index strictly less than producer.base.output_count.
 * @param allocator Callbacks to copy, or NULL for defaults; context remains host-owned and outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_sf_marker_shuffle_init(
    asig_sf_marker_shuffle *self,
    double sample_rate,
    int frames,
    const asig_sf_marker_shuffler *producer,
    size_t channel,
    const asig_allocator *allocator
);

/**
 * @brief Copy a complete channel block and apply configured arithmetic.
 * @param self Uninitialized/destroyed storage for init; initialized live storage for process; initialized, zeroed or NULL for destroy. Init failure leaves storage destroyable.
 */
void asig_sf_marker_shuffle_process(asig_sf_marker_shuffle *self);

/**
 * @brief Unregister, release owned output and clear storage; the producer remains untouched.
 * @param self Uninitialized/destroyed storage for init; initialized live storage for process; initialized, zeroed or NULL for destroy. Init failure leaves storage destroyable.
 */
void asig_sf_marker_shuffle_destroy(asig_sf_marker_shuffle *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_SF_MARKER_SHUFFLE_H
