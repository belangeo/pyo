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
 * @file output.h
 * @brief Independently scheduled arithmetic views of borrowed raw output blocks.
 */
#ifndef ASIG_OUTPUT_H
#define ASIG_OUTPUT_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Publishes one producer output with independent arithmetic and scheduling.
 *
 * The source owner must outlive the view. This object copies a component block and applies
 * arithmetic without invoking or advancing its producer. Do not copy or move initialized views.
 *
 * Owned component view borrowing a stable source stream descriptor.
 */
typedef struct
{
    asig_object base; /**< Owned output, scheduling, and arithmetic state. */
    const asig_stream *source; /**< Borrowed source of at least base.bufsize samples. */
} asig_output;

/**
 * @brief Initialize an inactive component view without registering it.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive output block length in samples.
 * @param source Borrowed initialized raw or processed stream with at least frames samples.
 * @param allocator Callbacks to copy, or NULL for standard allocation; may point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_output_init(
    asig_output *self,
    double sample_rate,
    int frames,
    const asig_stream *source,
    const asig_allocator *allocator
);

/**
 * @brief Copy a complete source block and apply native output arithmetic without allocating.
 * @param self Initialized view with a live source; hosts serialize source updates and processing.
 */
void asig_output_process(asig_output *self);

/**
 * @brief Change the borrowed source without changing scheduling or arithmetic.
 * @param self Initialized view.
 * @param source Borrowed stream of at least base.bufsize samples, kept alive while connected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current connection.
 */
asig_status asig_output_set_source(asig_output *self, const asig_stream *source);

/**
 * @brief Unregister and release this view's output; borrowed source storage is unchanged.
 * @param self Initialized, zero-initialized, or destroyed view; NULL is accepted.
 */
void asig_output_destroy(asig_output *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_OUTPUT_H
