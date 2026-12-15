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

/** @file osc_data_receive.h
 * @brief Typed OSC polling and pattern matching.
 */
#ifndef ASIG_OSC_DATA_RECEIVE_H
#define ASIG_OSC_DATA_RECEIVE_H

#include "allocator.h"
#include "stream.h"
#include "server.h"
#include "osc_value.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Refresh host-side filter data immediately before each message is matched.
 * @param object Borrowed host owner; may call asig_osc_data_receive_set_patterns on its receiver.
 * @return ASIG_OK or an error; failed preparation skips that message and ends the current poll.
 */
typedef asig_status (*asig_osc_filter_prepare)(void *object);

/**
 * @brief Receives data values over a network via the Open Sound Control protocol.
 *
 * Uses OSC to receive values from other software or other computers. When a message is received, the
 * configured host callback receives the destination address and typed values.
 *
 * Keep initialized storage stable and serialize edits/polling/destruction. Callbacks run synchronously on
 * the polling thread and receive borrowed data. One message invokes at most one callback even if several
 * patterns match. Edits are safe during callbacks. Destruction requested during polling is deferred until
 * the current liblo receive call unwinds; self's storage and callback owner remain alive until process returns.
 *
 * Processing-only typed OSC receiver owning a socket and pattern snapshot.
 */
typedef struct
{
    asig_allocator allocator; /**< Copied allocator for patterns and decoded descriptors; context outlives self. */
    asig_stream stream; /**< Owned processing-only scheduling stream. */
    double sr; /**< Effective processing rate in Hz. */
    int bufsize; /**< Effective block length. */
    void *handle; /**< Private owned UDP server. */
    char **patterns; /**< Owned pattern strings and vector. */
    size_t pattern_count; /**< Number of registered patterns, including duplicates. */
    asig_osc_callback callback; /**< Borrowed typed-message callback. */
    asig_osc_filter_prepare prepare; /**< Optional borrowed host filter refresh hook. */
    void *object; /**< Borrowed owner supplied to both callbacks. */
    int processing; /**< Nonzero while polling. */
    int destroy_pending; /**< Deferred teardown requested by a callback. */
    asig_status last_status; /**< Last polling, preparation or allocation result. */
} asig_osc_data_receive;

/**
 * @brief Bind a UDP socket and initialize an inactive, unregistered receiver.
 * @param self Uninitialized or destroyed stable storage; failure is safe to destroy.
 * @param sample_rate Finite positive rate in Hz.
 * @param frames Positive scheduling block length.
 * @param port UDP listening port, 0 through 65535; zero chooses an available port.
 * @param patterns Borrowed count-element array of NUL-terminated OSC patterns beginning with /; copied.
 * @param count Pattern count; zero permits patterns to be NULL and matches no messages.
 * @param callback Non-NULL message callback; borrowed descriptors expire on return.
 * @param prepare Optional host refresh hook before each match, or NULL for a fixed native pattern snapshot.
 * @param object Borrowed owner passed unchanged to callbacks; host keeps it alive through polling.
 * @param allocator Callbacks to copy, or NULL for defaults; context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, ASIG_OUT_OF_MEMORY or ASIG_IO_ERROR.
 */
asig_status asig_osc_data_receive_init(
    asig_osc_data_receive *self,
    double sample_rate,
    int frames,
    int port,
    const char *const *patterns,
    size_t count,
    asig_osc_callback callback,
    asig_osc_filter_prepare prepare,
    void *object,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registration.
 * @param self Uninitialized or destroyed stable storage; failure is safe to destroy.
 * @param server Initialized server; subsequent changes do not reconfigure self.
 * @param port UDP listening port, 0 through 65535; zero chooses an available port.
 * @param patterns Borrowed count-element array of NUL-terminated OSC patterns beginning with /; copied.
 * @param count Pattern count; zero permits patterns to be NULL and matches no messages.
 * @param callback Non-NULL message callback; borrowed descriptors expire on return.
 * @param prepare Optional host refresh hook before each match, or NULL for a fixed native pattern snapshot.
 * @param object Borrowed owner passed unchanged to callbacks; host keeps it alive through polling.
 * @param allocator Callbacks to copy, or NULL for defaults; context outlives self.
 * @return Same result and failure guarantees as asig_osc_data_receive_init.
 */
asig_status asig_osc_data_receive_init_from_server(
    asig_osc_data_receive *self,
    const asig_server *server,
    int port,
    const char *const *patterns,
    size_t count,
    asig_osc_callback callback,
    asig_osc_filter_prepare prepare,
    void *object,
    const asig_allocator *allocator
);

/**
 * @brief Replace the complete pattern snapshot atomically, including from a callback.
 * @param self Initialized receiver or valid initialization in progress.
 * @param patterns Borrowed count-element array of OSC patterns beginning with /; copied before old storage is freed.
 * @param count Pattern count; zero permits patterns to be NULL.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure preserves all previous patterns.
 */
asig_status asig_osc_data_receive_set_patterns(asig_osc_data_receive *self, const char *const *patterns, size_t count);

/**
 * @brief Drain currently available UDP messages in packet order without waiting for future input.
 * @param self Initialized receiver with a live callback owner; recursive polling fails.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, ASIG_IO_ERROR, ASIG_OUT_OF_MEMORY or a host preparation error. Malformed/unsupported data never reaches the callback.
 */
asig_status asig_osc_data_receive_process(asig_osc_data_receive *self);

/**
 * @brief Read the actual bound UDP port.
 * @param self Initialized receiver.
 * @return Bound port, or zero when no socket exists.
 */
int asig_osc_data_receive_get_port(asig_osc_data_receive *self);

/**
 * @brief Unregister, close the socket and release pattern storage, deferring teardown inside callbacks.
 * @param self Initialized, zeroed or destroyed storage; NULL/repeated calls are accepted. Keep storage alive until a current process call returns.
 */
void asig_osc_data_receive_destroy(asig_osc_data_receive *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_OSC_DATA_RECEIVE_H
