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

/** @file osc_data_send.h
 * @brief Scheduled typed OSC sending with deferred LIFO preparation.
 */
#ifndef ASIG_OSC_DATA_SEND_H
#define ASIG_OSC_DATA_SEND_H

#include "allocator.h"
#include "stream.h"
#include "server.h"
#include "osc_message.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Prepare live host values just before their scheduled send.
 * @param object Borrowed retained queue owner; host values may have changed since enqueue.
 * @param message Initialized destination; replace it with asig_osc_message_set before returning success.
 * @return ASIG_OK or an error; a failed entry is removed and remaining entries wait for the next process call.
 */
typedef asig_status (*asig_osc_message_prepare)(void *object, asig_osc_message *message);

/**
 * @brief Retain or release one queued host owner on the host processing thread.
 * @param object Queue owner supplied during enqueue; callbacks are paired exactly once per successful enqueue.
 */
typedef void (*asig_osc_owner_hook)(void *object);

/** @brief Private owned pending-message node. */
struct asig_osc_pending;

/**
 * @brief Sends data values over a network via the Open Sound Control protocol.
 *
 * Uses OSC to share values with other software or other computers. Values are sent as a sequence of
 * typed elements.
 *
 * Keep storage stable and serialize edits, rendering and destruction. Deferred owners outlive preparation;
 * paired hooks can retain them. Stop/play preserves the pending stack. Networking/preparation may allocate.
 * Destruction during a preparation callback is deferred until processing unwinds; keep self's storage alive.
 *
 * Scheduled typed sender owning a LIFO queue, copied signature/destination and prepared messages.
 */
typedef struct
{
    asig_allocator allocator; /**< Copied allocator for strings/nodes; context outlives self. */
    asig_stream stream; /**< Owned processing-only scheduling stream. */
    double sr; /**< Effective rate snapshot in Hz. */
    int bufsize; /**< Effective block length snapshot. */
    void *handle; /**< Private owned liblo destination. */
    char *host; /**< Owned host, or NULL for the default. */
    char *path; /**< Owned exact destination path. */
    char *types; /**< Owned supported tag string without a leading comma. */
    struct asig_osc_pending *pending; /**< Owned pending stack. */
    size_t pending_count; /**< Number of queued entries, excluding one currently preparing. */
    int processing; /**< Nonzero while the stack is being dispatched. */
    int destroy_pending; /**< Deferred destruction requested by a callback. */
    asig_status last_status; /**< Last transport/preparation result. */
} asig_osc_data_send;

/**
 * @brief Initialize an inactive, unregistered sender with an empty stack.
 * @param self Uninitialized or destroyed stable storage; failure is safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive scheduling block length.
 * @param types Supported tag sequence ihfdsbmcTFN, copied; empty permits a zero-argument message.
 * @param host NUL-terminated destination host to copy; NULL selects localhost.
 * @param port Destination UDP port, 1 through 65535.
 * @param path NUL-terminated OSC path beginning with /, copied.
 * @param allocator Callbacks to copy, or NULL for defaults; context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, ASIG_OUT_OF_MEMORY or ASIG_IO_ERROR.
 */
asig_status asig_osc_data_send_init(
    asig_osc_data_send *self,
    double sample_rate,
    int frames,
    const char *types,
    const char *host,
    int port,
    const char *path,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registration.
 * @param self Uninitialized or destroyed stable storage; failure is safe to destroy.
 * @param server Initialized server; later configuration changes do not reconfigure self.
 * @param types Supported tag sequence ihfdsbmcTFN, copied; empty permits a zero-argument message.
 * @param host NUL-terminated destination host to copy; NULL selects localhost.
 * @param port Destination UDP port, 1 through 65535.
 * @param path NUL-terminated OSC path beginning with /, copied.
 * @param allocator Callbacks to copy, or NULL for defaults; context outlives self.
 * @return Same result and failure guarantees as asig_osc_data_send_init.
 */
asig_status asig_osc_data_send_init_from_server(
    asig_osc_data_send *self,
    const asig_server *server,
    const char *types,
    const char *host,
    int port,
    const char *path,
    const asig_allocator *allocator
);

/**
 * @brief Queue an owned snapshot for the next active processing block, newest first.
 * @param self Initialized sender.
 * @param values Borrowed count-element values matching the sender signature; payloads are copied during this call.
 * @param count Value count equal to the signature length, including boolean/nil tags.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure leaves the stack unchanged.
 */
asig_status asig_osc_data_send_enqueue_values(asig_osc_data_send *self, const asig_osc_value *values, size_t count);

/**
 * @brief Queue a deferred host preparation without snapshotting its values.
 * @param self Initialized sender.
 * @param object Host owner retained with retain/release, or borrowed until dispatch/cancellation when both are NULL.
 * @param prepare Non-NULL host preparation callback, called at dispatch time with the retained object.
 * @param retain Optional paired owner retain hook; called after successful node preparation.
 * @param release Optional paired release hook; called after dispatch/cancellation/destruction.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure calls neither hook.
 */
asig_status asig_osc_data_send_enqueue_deferred(
    asig_osc_data_send *self,
    void *object,
    asig_osc_message_prepare prepare,
    asig_osc_owner_hook retain,
    asig_osc_owner_hook release
);

/**
 * @brief Drain the current stack in LIFO order during a scheduled block.
 * @param self Initialized sender; recursive processing fails. Hosts may enqueue during preparation.
 * @return ASIG_OK, ASIG_IO_ERROR, or a preparation error; failed preparation removes that entry and retains the rest.
 */
asig_status asig_osc_data_send_process(asig_osc_data_send *self);

/**
 * @brief Inspect a borrowed deferred owner for host lifetime traversal.
 * @param self Initialized sender, serialized with processing/edits.
 * @param index Zero-based LIFO index, less than pending_count.
 * @return Borrowed owner until queue edits, or NULL for an invalid index or a snapshot entry.
 */
void * asig_osc_data_send_pending_object(const asig_osc_data_send *self, size_t index);

/**
 * @brief Unregister, cancel queued entries and close the destination.
 * @param self Initialized, zeroed or destroyed storage; NULL/repeated calls are accepted. During processing, teardown is deferred until its callback returns.
 */
void asig_osc_data_send_destroy(asig_osc_data_send *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_OSC_DATA_SEND_H
