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

/** @file osc_receiver.h
 * @brief Scheduled UDP receiver owning latest values by OSC path.
 */
#ifndef ASIG_OSC_RECEIVER_H
#define ASIG_OSC_RECEIVER_H

#include "allocator.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Private address storage owned by the receiver. */
struct asig_osc_address;

/**
 * @brief Receives values over a network via the Open Sound Control protocol.
 *
 * Uses the OSC protocol to receive values from other software or other computers. Get a value at the
 * beginning of each buffer size and fill its buffer with it.
 *
 * Scheduled UDP receiver owning latest values by OSC path. Do not copy or move initialized storage.
 */
typedef struct
{
    asig_allocator allocator; /**< Copied allocator for owned address storage. */
    asig_stream stream; /**< Owned processing-only stream with no audio buffer. */
    double sr; /**< Effective rate snapshot in Hz. */
    int bufsize; /**< Effective block length in samples. */
    void *handle; /**< Private owned liblo UDP server. */
    struct asig_osc_address *addresses; /**< Owned stable linked address records. */
    asig_status last_status; /**< Last polling or handler failure. */
} asig_osc_receiver;

/**
 * @brief Initialize an inactive, unregistered receiver and bind its UDP socket.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive rate in Hz.
 * @param frames Positive scheduling block length in samples.
 * @param port UDP listening port 0 through 65535; zero chooses an available port.
 * @param allocator Copied callbacks or NULL for defaults; context must outlive self; may point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, ASIG_OUT_OF_MEMORY, or ASIG_IO_ERROR for socket/server creation failure.
 */
asig_status asig_osc_receiver_init(
    asig_osc_receiver *self,
    double sample_rate,
    int frames,
    int port,
    const asig_allocator *allocator
);

/**
 * @brief Initialize using effective server configuration, without registration.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param server Initialized server whose effective configuration is copied.
 * @param port UDP listening port 0 through 65535; zero chooses an available port.
 * @param allocator Copied callbacks or NULL for defaults; context must outlive self; may point inside self.
 * @return Same status and failure guarantees as asig_osc_receiver_init.
 */
asig_status asig_osc_receiver_init_from_server(
    asig_osc_receiver *self,
    const asig_server *server,
    int port,
    const asig_allocator *allocator
);

/**
 * @brief Unregister, close the UDP socket, and release all address records.
 * @param self Initialized, zero-initialized, or destroyed storage; NULL accepted.
 * Disconnect audio views before destruction. Repeated calls are safe.
 */
void asig_osc_receiver_destroy(asig_osc_receiver *self);

/**
 * @brief Drain currently available messages without blocking for future packets.
 * @param self Initialized receiver; serialize edits, polling, and destruction on the host thread.
 * @return ASIG_OK, ASIG_OUT_OF_MEMORY for address storage, or ASIG_IO_ERROR for receive failure. Unknown paths are
 * stored. liblo may allocate internally; this is not a hard real-time operation.
 */
asig_status asig_osc_receiver_process(asig_osc_receiver *self);

/**
 * @brief Add a copied path, or reset its existing value to zero.
 * @param self Initialized receiver; serialize edits, polling, and destruction on the host thread.
 * @param path Nonempty NUL-terminated OSC path beginning with slash; copied.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure preserves existing values.
 */
asig_status asig_osc_receiver_add_address(asig_osc_receiver *self, const char *path);

/**
 * @brief Remove a stored path; existing views subsequently read zero until it is stored again.
 * @param self Initialized receiver; serialize edits, polling, and destruction on the host thread.
 * @param path NUL-terminated stored path.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT if absent or invalid.
 */
asig_status asig_osc_receiver_del_address(asig_osc_receiver *self, const char *path);

/**
 * @brief Set the latest value, copying an unknown path when needed.
 * @param self Initialized receiver; serialize edits, polling, and destruction on the host thread.
 * @param path Nonempty NUL-terminated OSC path beginning with slash; copied if new.
 * @param value Latest control value; retained in double precision until a view narrows it.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure preserves existing values.
 */
asig_status asig_osc_receiver_set_value(asig_osc_receiver *self, const char *path, double value);

/**
 * @brief Read a stored control value without allocation.
 * @param self Initialized receiver kept alive by the host.
 * @param path NUL-terminated exact OSC path.
 * @param value Destination, written only when the path is present.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT for a missing path or invalid argument.
 */
asig_status asig_osc_receiver_get_value(const asig_osc_receiver *self, const char *path, double *value);

/**
 * @brief Read the bound UDP port.
 * @param self Initialized receiver; serialize edits, polling, and destruction on the host thread.
 * @return Actual port, useful after initialization with zero; zero if no server exists.
 */
int asig_osc_receiver_get_port(asig_osc_receiver *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_OSC_RECEIVER_H
