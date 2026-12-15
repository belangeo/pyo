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

/** @file osc_list_receive.h
 * @brief Audio view of one component of an OSC vector, with optional sample smoothing.
 */
#ifndef ASIG_OSC_LIST_RECEIVE_H
#define ASIG_OSC_LIST_RECEIVE_H

#include "object.h"
#include "osc_list_receiver.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Receives list of values over a network via the Open Sound Control protocol.
 *
 * Uses the OSC protocol to receive list of floating-point values from other software or other computers.
 * The list are converted into audio streams. Get values at the beginning of each buffer size and fill
 * buffers with them.
 *
 * Audio view of one component of an OSC vector, with optional sample smoothing. Do not copy or move
 * initialized storage.
 */
typedef struct
{
    asig_object base; /**< Owned output, scheduling, and arithmetic. */
    const asig_osc_list_receiver *receiver; /**< Borrowed producer polled before this view. */
    int component; /**< Fixed component index, zero through receiver->num-1. */
    char *path; /**< Owned exact OSC path. */
    asig_sample value; /**< Smoothing history, preserved through stop/play. */
    asig_sample factor; /**< Sample-precision coefficient 1/(0.01*sample rate). */
    int interpolation; /**< One enables smoothing; other integers select a constant block. */
} asig_osc_list_receive;

/**
 * @brief Initialize an inactive audio view without registering it.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive audio block length in samples.
 * @param receiver Borrowed initialized receiver with matching configuration; keep alive until disconnection.
 * @param path Exact nonempty OSC path beginning with slash; copied; must already exist on receiver.
 * @param component Component index, zero through receiver->num-1; fixed for this view lifetime.
 * @param allocator Copied callbacks or NULL for defaults; context must outlive self; may point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY. Path must already exist on receiver; failure is safe
 * to destroy.
 */
asig_status asig_osc_list_receive_init(
    asig_osc_list_receive *self,
    double sample_rate,
    int frames,
    const asig_osc_list_receiver *receiver,
    const char *path,
    int component,
    const asig_allocator *allocator
);

/**
 * @brief Initialize using effective server configuration.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param server Initialized server whose effective rate and block length are copied.
 * @param receiver Borrowed initialized receiver with matching configuration; keep alive until disconnection.
 * @param path Exact nonempty OSC path beginning with slash; copied; must already exist on receiver.
 * @param component Component index, zero through receiver->num-1; fixed for this view lifetime.
 * @param allocator Copied callbacks or NULL for defaults; context must outlive self; may point inside self.
 * @return Same status and failure guarantees as asig_osc_list_receive_init.
 */
asig_status asig_osc_list_receive_init_from_server(
    asig_osc_list_receive *self,
    const asig_server *server,
    const asig_osc_list_receiver *receiver,
    const char *path,
    int component,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release the path and audio output.
 * @param self Initialized, zero-initialized, or destroyed storage; NULL accepted.
 * Borrowed receiver remains unchanged. Repeated calls are safe.
 */
void asig_osc_list_receive_destroy(asig_osc_list_receive *self);

/**
 * @brief Sample the latest control once, fill one block, then apply arithmetic.
 * @param self Initialized audio view; serialize edits and rendering.
 * Poll the receiver first. Missing/deleted paths read zero. Default smoothing uses value += (target-value)*factor per
 * sample; no allocation or networking occurs here.
 */
void asig_osc_list_receive_process(asig_osc_list_receive *self);

/**
 * @brief Set smoothing mode without resetting history.
 * @param self Initialized audio view; serialize edits and rendering.
 * @param enabled One enables smoothing; any other value disables it, preserving existing selector behavior.
 * Changes take effect on the next processed block.
 */
void asig_osc_list_receive_set_interpolation(asig_osc_list_receive *self, int enabled);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_OSC_LIST_RECEIVE_H
