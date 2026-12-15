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

/** @file call_always.h
 * @brief Once-per-block dispatcher with a Python-independent callback.
 */
#ifndef ASIG_CALL_ALWAYS_H
#define ASIG_CALL_ALWAYS_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Synchronous event callback on the host's processing thread.
 * @param object Borrowed host owner; keep it alive through callback return.
 * @param offset Zero, the beginning of the current processing block.
 * The callback may edit controls or scheduling. Recursive processing is rejected. Destruction
 * is deferred until the current process call returns; keep native storage stationary until then.
 * The core does not acquire the GIL, create threads, allocate callback payloads or retain the owner.
 */
typedef void (*asig_call_always_callback)(void *object, int offset);

/**
 * @brief Calls a host callback every processing block.
 *
 * No allocation occurs during processing except work performed by the host callback.
 * Serialize all access and keep borrowed providers/owners alive through the active process call.
 * Initialized objects must remain at stable addresses and be destroyed before reinitialization.
 *
 * Once-per-block dispatcher with owned silent output and scheduling state.
 */
typedef struct asig_call_always
{
    asig_object base; /**< Owned scheduler, fixed configuration and silent readable block. */
    asig_call_always_callback callback; /**< Optional synchronous host callback. */
    void *object; /**< Borrowed callback owner. */
    int processing; /**< Nonzero inside a process call; recursive processing is rejected. */
    int destroy_pending; /**< Deferred destruction requested by a callback. */
} asig_call_always;

/**
 * @brief Initialize inactive, unregistered state and an owned zero-filled output block.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive sample rate in Hz.
 * @param frames Positive block length in samples.
 * @param callback Optional block callback; NULL performs no host work.
 * @param object Borrowed callback owner; kept alive throughout each process call.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve existing state.
 */
asig_status asig_call_always_init(
    asig_call_always *self,
    double sample_rate,
    int frames,
    asig_call_always_callback callback,
    void *object,
    const asig_allocator *allocator
);

/**
 * @brief Initialize with a snapshot of the effective server rate and block length.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param server Initialized server whose effective rate and block size are copied.
 * @param callback Optional block callback; NULL performs no host work.
 * @param object Borrowed callback owner; kept alive throughout each process call.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve existing state.
 */
asig_status asig_call_always_init_from_server(
    asig_call_always *self,
    const asig_server *server,
    asig_call_always_callback callback,
    void *object,
    const asig_allocator *allocator
);

/**
 * @brief Process one block synchronously without core allocation.
 * Recursive calls fail; inactive streams may still be processed explicitly. Callback-driven stop
 * takes effect for future scheduled blocks.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_call_always_process(asig_call_always *self);

/**
 * @brief Replace the callback without changing timer or change-detection history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param callback Optional block callback; NULL performs no host work.
 * @param object Borrowed callback owner; kept alive throughout each process call.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_call_always_set_callback(asig_call_always *self, asig_call_always_callback callback, void *object);

/**
 * @brief Unregister and release output, deferring destruction requested inside a callback.
 * @param self Initialized, zeroed or destroyed storage; NULL/repeated calls are accepted. Keep storage alive until process returns.
 */
void asig_call_always_destroy(asig_call_always *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_CALL_ALWAYS_H
