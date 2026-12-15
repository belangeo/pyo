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

/** @file input.h
 * @brief Native input-channel extraction from a live interleaved capture descriptor.
 */
#ifndef ASIG_INPUT_H
#define ASIG_INPUT_H

#include "object.h"
#include "server.h"
#include "input_buffer.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Read from a numbered channel in an external audio signal.
 *
 * Keep initialized storage and the capture descriptor stable. The host serializes buffer edits, rendering
 * and destruction, and keeps readable sample storage alive until replacement or disconnection. Input rate
 * and block length are fixed at construction. Input channels snapshot the source stride; a changed stride
 * or unavailable source supplies silence. A short capture block supplies its prefix and a zero-filled tail,
 * without resampling. A channel outside the captured stride leaves the previous output block in place before
 * arithmetic, including repeated mul/add application. Stop/play retains this output history.
 *
 * Owned mono capture reader borrowing a live host descriptor.
 */
typedef struct
{
    asig_object base; /**< Owned scheduling, arithmetic, output and configuration snapshot. */
    const asig_input_buffer *input; /**< Borrowed stable live capture descriptor. */
    int input_channels; /**< Channel stride captured when connecting the source. */
    int channel; /**< Selected channel index; any int is accepted. */
} asig_input;

/**
 * @brief Initialize an inactive, unregistered input reader with silent output and unit arithmetic.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive output block length in samples; output allocation must fit size_t.
 * @param input Borrowed descriptor with valid nonnegative dimensions; it and its readable samples outlive access.
 * @param channel Channel index; indices outside [0,input->channels) leave output contents unchanged before arithmetic.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY. No stream is registered.
 */
asig_status asig_input_init(
    asig_input *self,
    double sample_rate,
    int frames,
    const asig_input_buffer *input,
    int channel,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from an effective server configuration snapshot without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; later configuration changes do not reconfigure self.
 * @param input Borrowed live descriptor with valid dimensions; its owner outlives connection.
 * @param channel Selected channel index; any int is accepted.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_input_init_from_server(
    asig_input *self,
    const asig_server *server,
    const asig_input_buffer *input,
    int channel,
    const asig_allocator *allocator
);

/**
 * @brief Read one capture channel, then apply native arithmetic without allocation or host calls.
 * @param self Initialized processor; serialize access with capture publication and all edits.
 */
void asig_input_process(asig_input *self);

/**
 * @brief Connect a new live capture descriptor and snapshot its channel stride without clearing output.
 * @param self Initialized reader.
 * @param input Borrowed descriptor with valid dimensions; its owner outlives the connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection and stride.
 */
asig_status asig_input_set_source(asig_input *self, const asig_input_buffer *input);

/**
 * @brief Unregister and free owned output; capture storage remains host-owned.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_input_destroy(asig_input *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_INPUT_H
