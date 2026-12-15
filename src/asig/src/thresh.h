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

/** @file thresh.h
 * @brief Native Thresh processing and ownership.
 */
#ifndef ASIG_THRESH_H
#define ASIG_THRESH_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Informs when a signal crosses a threshold.
 *
 * Thresh sends a trigger when a signal crosses a threshold. The `dir` parameter can be used to set the
 * crossing mode, down-up, up-down, or both.
 *
 * Owns Thresh state; borrowed stream owners must outlive connections.
 */
typedef struct asig_thresh
{
    asig_object base; /**< Owned scheduling, output and arithmetic. */
    const asig_stream *input_stream; /**< Borrowed trigger/source block; owner must outlive connection. */
    int dir; /**< Counter/threshold direction mode, zero through two. */
    int ready; /**< Threshold crossing arm state retained between samples and blocks. */
    double threshold; /**< Scalar threshold control, sampled at processing precision. */
    const asig_stream *threshold_stream; /**< Optional borrowed audio threshold control. */
    void (*process)(struct asig_thresh *self); /**< Cached scalar/audio generation kernel. */
} asig_thresh;

/**
 * @brief Initialize an inactive, unregistered processor with default controls.
 * Defaults: threshold zero, rising mode and disarmed state. Input is compared to threshold, rather than tested as a trigger.
 * Connect required input streams and configure required lists before processing. Serialize access with rendering.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive rate in Hz, snapshotted for processing and scheduling.
 * @param frames Positive fixed processing block length in samples.
 * @param allocator Copied callbacks or NULL for default; may point inside self. Context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_thresh_init(asig_thresh *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Initialize from the effective server rate/block snapshot without registering the stream.
 * @param self Uninitialized or destroyed storage; failed initialization is safe to destroy.
 * @param server Initialized server whose effective configuration is copied; no ownership is taken.
 * @param allocator Copied callbacks or NULL for default; context must outlive self and may point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_thresh_init_from_server(
    asig_thresh *self,
    const asig_server *server,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release owned buffers; borrowed providers remain unchanged.
 * @param self Initialized, zero-initialized or destroyed object; NULL is accepted.
 */
void asig_thresh_destroy(asig_thresh *self);

/**
 * @brief Render one complete block and apply current output arithmetic.
 * Modes zero/one/two detect rising/falling/both crossings using the retained arm state. Rendering allocates no storage. No host callback is invoked.
 * @param self Initialized object with live compatible connections; serialize edits with processing.
 */
void asig_thresh_process(asig_thresh *self);

/**
 * @brief Replace the input connection or scalar control without resetting history.
 * @param self Initialized processor; serialize edits with rendering.
 * @param value Ignored for a required source connection.
 * @param source Required borrowed stream with at least base.bufsize samples.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves existing state.
 */
asig_status asig_thresh_set_input(asig_thresh *self, double value, const asig_stream *source);

/**
 * @brief Replace the threshold connection or scalar control without resetting history.
 * @param self Initialized processor; serialize edits with rendering.
 * @param value Finite scalar control; used when source is NULL. Dimensionless.
 * @param source Optional borrowed compatible control; NULL selects the scalar. Keep provider alive until replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves existing state.
 */
asig_status asig_thresh_set_threshold(asig_thresh *self, double value, const asig_stream *source);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_THRESH_H
