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

/** @file trig_func.h
 * @brief Native TrigFunc processing and ownership.
 */
#ifndef ASIG_TRIG_FUNC_H
#define ASIG_TRIG_FUNC_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Dispatch one exact trigger synchronously.
 * @param object Borrowed host owner retained until dispatch returns.
 * @return Nonzero to continue scanning this block; zero to abort it.
 */
typedef int (*asig_trig_func_callback)(void *object);

/**
 * @brief Trigger-driven function callback.
 *
 * Calls the configured host callback each time a trigger is received in the input.
 *
 * Owns TrigFunc state; borrowed stream owners must outlive connections.
 */
typedef struct asig_trig_func
{
    asig_object base; /**< Owned scheduling, output and arithmetic. */
    const asig_stream *input_stream; /**< Borrowed trigger/source block; owner must outlive connection. */
    asig_trig_func_callback callback; /**< Optional host callback; NULL disables dispatch. */
    void *object; /**< Borrowed opaque callback owner. */
    void (*process)(struct asig_trig_func *self); /**< Cached scalar/audio generation kernel. */
} asig_trig_func;

/**
 * @brief Initialize an inactive, unregistered processor with default controls.
 * Defaults: callback disabled and silent output. Output arithmetic is not applied.
 * Connect required input streams and configure required lists before processing. Serialize access with rendering.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive rate in Hz, snapshotted for processing and scheduling.
 * @param frames Positive fixed processing block length in samples.
 * @param allocator Copied callbacks or NULL for default; may point inside self. Context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_trig_func_init(asig_trig_func *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Initialize from the effective server rate/block snapshot without registering the stream.
 * @param self Uninitialized or destroyed storage; failed initialization is safe to destroy.
 * @param server Initialized server whose effective configuration is copied; no ownership is taken.
 * @param allocator Copied callbacks or NULL for default; context must outlive self and may point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_trig_func_init_from_server(
    asig_trig_func *self,
    const asig_server *server,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release owned buffers; borrowed providers remain unchanged.
 * @param self Initialized, zero-initialized or destroyed object; NULL is accepted.
 */
void asig_trig_func_destroy(asig_trig_func *self);

/**
 * @brief Render one complete block and apply current output arithmetic.
 * Events are exact samples equal to one. Rendering allocates no storage. An explicit host callback may run synchronously.
 * @param self Initialized object with live compatible connections; serialize edits with processing.
 */
void asig_trig_func_process(asig_trig_func *self);

/**
 * @brief Replace the input connection or scalar control without resetting history.
 * @param self Initialized processor; serialize edits with rendering.
 * @param value Ignored for a required source connection.
 * @param source Required borrowed stream with at least base.bufsize samples.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves existing state.
 */
asig_status asig_trig_func_set_input(asig_trig_func *self, double value, const asig_stream *source);

/**
 * @brief Replace synchronous trigger dispatch and its opaque owner.
 * Callbacks may edit future dispatch; retain old connected sources until the current process call returns.
 * @param self Initialized processor.
 * @param callback Host callback, or NULL to disable dispatch. A zero result aborts the remaining block.
 * @param object Borrowed owner passed unchanged to callback; NULL is valid if accepted by callback. Keep it live through dispatch.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves existing state.
 */
asig_status asig_trig_func_set_callback(asig_trig_func *self, asig_trig_func_callback callback, void *object);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_TRIG_FUNC_H
