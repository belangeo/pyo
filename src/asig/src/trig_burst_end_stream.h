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

/** @file trig_burst_end_stream.h
 * @brief Independent TrigBurstEndStream component view borrowing a stable producer block.
 */
#ifndef ASIG_TRIG_BURST_END_STREAM_H
#define ASIG_TRIG_BURST_END_STREAM_H

#include "output.h"
#include "trig_burster.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Provides the end-of-burst trigger output of asig_trig_burster.
 *
 * See asig_trig_burster for the signal generation or processing behavior.
 *
 * Keep initialized storage stable and serialize edits, processing and destruction. Borrowed source and RNG
 * owners outlive their connections. Processing allocates nothing and calls no host callbacks.
 *
 * Independent TrigBurstEndStream component view borrowing a stable producer block.
 */
typedef struct asig_trig_burst_end_stream
{
    asig_output output; /**< Owned native view, independent arithmetic and scheduling. */
} asig_trig_burst_end_stream;

/**
 * @brief Initialize an inactive, unregistered component view without advancing its producer.
 * @param self Uninitialized or destroyed view storage; failure is safe to destroy.
 * @param producer Initialized producer; must remain alive until the view disconnects. Configuration is copied.
 * @param channel Voice index from zero through producer poly - 1.
 * @param allocator Callbacks to copy, or NULL for defaults; context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_trig_burst_end_stream_init(
    asig_trig_burst_end_stream *self,
    const asig_trig_burster *producer,
    int channel,
    const asig_allocator *allocator
);

/**
 * @brief Copy the component and apply independent arithmetic without allocation or producer advancement.
 * @param self Initialized view with a live producer; serialize all access.
 */
void asig_trig_burst_end_stream_process(asig_trig_burst_end_stream *self);

/**
 * @brief Unregister and release the view while leaving its producer unchanged.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_trig_burst_end_stream_destroy(asig_trig_burst_end_stream *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_TRIG_BURST_END_STREAM_H
