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
 * @file multi_output.h
 * @brief Owned processing state and stable raw component streams.
 */
#ifndef ASIG_MULTI_OUTPUT_H
#define ASIG_MULTI_OUTPUT_H

#include "allocator.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Multiple-output producer storage, configuration, and scheduling.
 *
 * Register only stream with the server. Outputs are borrowed readable descriptors, never
 * separate scheduled producers. Keep this object at a stable address and alive until every
 * output view disconnects. Hosts serialize all access; processing performs no allocation.
 */
typedef struct
{
    asig_allocator allocator; /**< Copied callbacks; context remains host-owned. */
    asig_stream stream; /**< Owned processing-only scheduling stream, with no audio buffer. */
    double sr; /**< Fixed processing sample rate in Hz. */
    int bufsize; /**< Fixed positive block length in samples. */
    size_t output_count; /**< Fixed number of raw component descriptors. */
    asig_stream *outputs; /**< Owned descriptor array; addresses remain stable until destruction. */
    asig_sample *samples; /**< Owned zero-initialized component blocks, in descriptor order. */
} asig_multi_output;

/**
 * @brief Check block length and output count without allocating or changing state.
 * @param frames Number of samples in each output block; must be positive.
 * @param output_count Number of component streams; must be positive.
 * @retval 1 Both dimensions are positive and descriptor/sample allocation products fit size_t.
 * @retval 0 A dimension is invalid or an allocation product would overflow.
 */
int asig_multi_output_size_is_valid(int frames, size_t output_count);

/**
 * @brief Initialize an inactive producer and its zero-filled raw component buffers.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive number of samples in each output block.
 * @param output_count Positive number of component streams; allocation products must fit size_t.
 * @param allocator Callbacks to copy, or NULL for the standard allocator; may point inside self.
 * @param process Callback that updates all components once per block, or NULL for host-driven filling.
 * @param object Borrowed callback owner; must outlive registration and all callbacks.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY. No stream is registered automatically.
 */
asig_status asig_multi_output_init(
    asig_multi_output *self,
    double sample_rate,
    int frames,
    size_t output_count,
    const asig_allocator *allocator,
    void (*process)(void *object),
    void *object
);

/**
 * @brief Return a readable raw output descriptor without advancing processing.
 * @param self Initialized producer, or NULL.
 * @param index Component index, less than output_count.
 * @return Borrowed descriptor stable until destruction, or NULL for an invalid producer/index.
 *     Storage is overwritten on subsequent producer blocks; keep the producer alive while connected.
 */
const asig_stream *asig_multi_output_get_output(const asig_multi_output *self, size_t index);

/**
 * @brief Unregister and release producer storage; consumers must disconnect first.
 * @param self Initialized, zero-initialized, or destroyed storage; NULL is accepted.
 */
void asig_multi_output_destroy(asig_multi_output *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_MULTI_OUTPUT_H
