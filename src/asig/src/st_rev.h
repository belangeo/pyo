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

/** @file st_rev.h
 * @brief Independently scheduled stereo reverb channel arithmetic view.
 */
#ifndef ASIG_ST_REV_H
#define ASIG_ST_REV_H

#include "object.h"
#include "st_reverb.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Provides the left or right reverberated channel output of asig_st_reverb.
 *
 * See asig_st_reverb for the signal generation or processing behavior.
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
} asig_st_rev;

/**
 * @brief Initialize an inactive, unregistered channel view with identity arithmetic.
 * @param self Uninitialized or destroyed storage; initialization failure is safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length no greater than the producer raw channel block length.
 * @param producer Initialized producer whose descriptor and sample storage outlive this view.
 * @param channel Raw channel index strictly less than producer.base.output_count.
 * @param allocator Callbacks to copy, or NULL for defaults; context remains host-owned and outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_st_rev_init(
    asig_st_rev *self,
    double sample_rate,
    int frames,
    const asig_st_reverb *producer,
    size_t channel,
    const asig_allocator *allocator
);

/**
 * @brief Initialize a view using the effective server configuration without registering a stream.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param server Initialized borrowed server whose effective dimensions are copied.
 * @param producer Initialized borrowed stereo producer that outlives the view.
 * @param channel Zero for left, one for right; other indices are invalid.
 * @param allocator Copied callbacks or NULL; retain their context until destruction.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_st_rev_init_from_server(
    asig_st_rev *self,
    const asig_server *server,
    const asig_st_reverb *producer,
    size_t channel,
    const asig_allocator *allocator
);

/**
 * @brief Copy a complete channel block and apply configured arithmetic.
 * @param self Initialized view with a live producer; serialize edits with rendering.
 */
void asig_st_rev_process(asig_st_rev *self);

/**
 * @brief Unregister, release owned output and clear storage; the producer remains untouched.
 * @param self Initialized, zero-initialized or destroyed storage; NULL is accepted.
 */
void asig_st_rev_destroy(asig_st_rev *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_ST_REV_H
