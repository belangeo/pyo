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

/** @file pattern.h
 * @brief Periodic scalar/audio timer with a Python-independent callback.
 */
#ifndef ASIG_PATTERN_H
#define ASIG_PATTERN_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Synchronous event callback on the host's processing thread.
 * @param object Borrowed host owner; keep it alive through callback return.
 * @param offset Zero-based sample offset in the current block.
 * The callback may edit controls or scheduling. Recursive processing is rejected. Destruction
 * is deferred until the current process call returns; keep native storage stationary until then.
 * The core does not acquire the GIL, create threads, allocate callback payloads or retain the owner.
 */
typedef void (*asig_pattern_callback)(void *object, int offset);

/**
 * @brief Periodically calls a host callback.
 *
 * The host starts the pattern timer through stream scheduling; initialization does not start it.
 *
 * No allocation occurs during processing except work performed by the host callback.
 * Serialize all access and keep borrowed providers/owners alive through the active process call.
 * Initialized objects must remain at stable addresses and be destroyed before reinitialization.
 *
 * Periodic scalar/audio timer with owned silent output and scheduling state.
 */
typedef struct asig_pattern
{
    asig_object base; /**< Owned scheduler, fixed configuration and silent readable block. */
    asig_pattern_callback callback; /**< Optional synchronous host callback. */
    void *object; /**< Borrowed callback owner. */
    int processing; /**< Nonzero inside a process call; recursive processing is rejected. */
    int destroy_pending; /**< Deferred destruction requested by a callback. */
    asig_sample sample_to_sec; /**< Sample-precision seconds advanced per sample. */
    double current_time; /**< Accumulated elapsed seconds. */
    double time; /**< Scalar interval, converted to sample precision at block entry. */
    const asig_stream *time_source; /**< Borrowed optional audio-rate interval in seconds. */
    int initial; /**< Begin the next block with an immediate first event. */
    void (*process)(struct asig_pattern *self); /**< Cached scalar/audio interval dispatch. */
} asig_pattern;

/**
 * @brief Initialize inactive, unregistered state and an owned zero-filled output block.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive sample rate in Hz.
 * @param frames Positive block length in samples.
 * @param time Finite delay/interval in seconds, representable at sample precision; zero or negative values are immediate.
 * @param callback Optional event callback; NULL disables dispatch and elapsed-time reset.
 * @param object Borrowed callback owner; kept alive throughout each process call.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve existing state.
 */
asig_status asig_pattern_init(
    asig_pattern *self,
    double sample_rate,
    int frames,
    double time,
    asig_pattern_callback callback,
    void *object,
    const asig_allocator *allocator
);

/**
 * @brief Initialize with a snapshot of the effective server rate and block length.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param server Initialized server whose effective rate and block size are copied.
 * @param time Finite delay/interval in seconds, representable at sample precision; zero or negative values are immediate.
 * @param callback Optional event callback; NULL disables dispatch and elapsed-time reset.
 * @param object Borrowed callback owner; kept alive throughout each process call.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve existing state.
 */
asig_status asig_pattern_init_from_server(
    asig_pattern *self,
    const asig_server *server,
    double time,
    asig_pattern_callback callback,
    void *object,
    const asig_allocator *allocator
);

/**
 * @brief Process one block synchronously without core allocation.
 * Scalar intervals and audio source pointers are sampled once per block; audio values remain live.
 * A finite initial interval seeds an immediate event; an invalid first audio value starts elapsed
 * time at zero. Each event resets elapsed time before calling
 * the host, then advances by sample_to_sec; overshoot is discarded. A reset during a callback
 * requests a fresh initial event in the next block.
 * Recursive calls fail; inactive streams may still be processed explicitly. Callback-driven stop
 * takes effect for future scheduled blocks; the current block finishes unless destruction is requested.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_pattern_process(asig_pattern *self);

/**
 * @brief Replace the callback without changing timer or change-detection history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param callback Optional event callback; NULL disables dispatch and elapsed-time reset.
 * @param object Borrowed callback owner; kept alive throughout each process call.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_pattern_set_callback(asig_pattern *self, asig_pattern_callback callback, void *object);

/**
 * @brief Unregister and release output, deferring destruction requested inside a callback.
 * @param self Initialized, zeroed or destroyed storage; NULL/repeated calls are accepted. Keep storage alive until process returns.
 */
void asig_pattern_destroy(asig_pattern *self);

/**
 * @brief Select scalar/audio seconds; the current block keeps its original scalar value or source.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param time Finite sample-representable scalar seconds, used when source is NULL; <=0 emits each sample.
 * @param source Optional borrowed compatible interval stream. Keep an old source alive until any current process returns; nonfinite audio intervals suppress events.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_pattern_set_time(asig_pattern *self, double time, const asig_stream *source);

/**
 * @brief Request an immediate first event at the next block; call when starting or restarting play.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_pattern_reset(asig_pattern *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_PATTERN_H
