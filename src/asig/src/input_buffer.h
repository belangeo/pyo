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

/** @file input_buffer.h
 * @brief Borrowed live interleaved capture-buffer descriptor.
 */
#ifndef ASIG_INPUT_BUFFER_H
#define ASIG_INPUT_BUFFER_H

#include "types.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Supplies an interleaved audio capture block to input processors.
 *
 * The host owns the samples and keeps this descriptor stable while consumers borrow it. Serialize all
 * descriptor edits and buffer replacement with rendering. A NULL data pointer denotes unavailable capture.
 *
 * Host-owned descriptor borrowing one interleaved block of sample-precision capture data.
 */
typedef struct
{
    const asig_sample *data; /**< Borrowed frame-major interleaved samples; no ownership transfer. */
    int frames; /**< Available frames per channel, zero or greater. */
    int channels; /**< Interleaved channel stride, zero or greater. */
} asig_input_buffer;

/**
 * @brief Check dimensions and sample-byte allocation products without accessing data.
 * @param frames Available frame count, zero or greater.
 * @param channels Interleaved channel count, zero or greater.
 * @retval 1 Dimensions are nonnegative and frames*channels*sizeof(asig_sample) fits size_t.
 * @retval 0 A dimension is negative or the product would overflow.
 */
int asig_input_buffer_size_is_valid(int frames, int channels);

/**
 * @brief Publish a borrowed capture block between serialized rendering calls.
 * @param self Writable descriptor; may be uninitialized before this call.
 * @param data Borrowed frame-major samples, at least frames*channels when non-NULL; NULL means unavailable.
 * @param frames Available frame count, zero or greater.
 * @param channels Interleaved channel count, zero or greater.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the descriptor. No allocation occurs.
 */
asig_status asig_input_buffer_set(asig_input_buffer *self, const asig_sample *data, int frames, int channels);

/**
 * @brief Disconnect capture storage and clear dimensions without freeing host-owned samples.
 * @param self Writable descriptor, or NULL; serialized consumers observe unavailable capture.
 */
void asig_input_buffer_clear(asig_input_buffer *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_INPUT_BUFFER_H
