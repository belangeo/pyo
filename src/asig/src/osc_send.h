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

/** @file osc_send.h
 * @brief Scheduled OSC float sending.
 */
#ifndef ASIG_OSC_SEND_H
#define ASIG_OSC_SEND_H

#include "allocator.h"
#include "stream.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Sends values over a network via the Open Sound Control protocol.
 *
 * Uses the OSC protocol to share values to other software or other computers. Only the first value of
 * each input buffer size will be sent on the OSC port.
 *
 * Keep storage stable and serialize edits, scheduling and sends. The input owner outlives its connection.
 * Counter starts at zero, increments before comparison, resets only after a send attempt and survives stop/play.
 * The wire tag is always f, including double builds. Transport calls may allocate internally in liblo.
 *
 * Processing-only OSC float sender with owned destination/path and borrowed input.
 */
typedef struct
{
    asig_allocator allocator; /**< Copied storage allocator; its context outlives self. */
    asig_stream stream; /**< Owned processing-only scheduling stream. */
    double sr; /**< Effective processing rate in Hz. */
    int bufsize; /**< Effective scheduling block length. */
    const asig_stream *input; /**< Borrowed block; only sample zero is sent. */
    void *handle; /**< Private owned UDP destination. */
    char *host; /**< Owned host string, or NULL for the local default. */
    char *path; /**< Owned OSC path. */
    int port; /**< Destination UDP port. */
    int count; /**< Retained elapsed-block count. */
    int buffer_rate; /**< Positive send interval in blocks. */
    asig_status last_status; /**< Last send result. */
} asig_osc_send;

/**
 * @brief Initialize an inactive, unregistered sender with a one-block send interval.
 * @param self Uninitialized or destroyed stable storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive scheduling block length in samples.
 * @param input Borrowed readable stream of at least frames samples; owner outlives connection.
 * @param host Borrowed NUL-terminated host, copied on success; NULL selects localhost.
 * @param port Destination UDP port, 1 through 65535.
 * @param path Borrowed NUL-terminated OSC path beginning with /; copied on success.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, ASIG_OUT_OF_MEMORY or ASIG_IO_ERROR.
 */
asig_status asig_osc_send_init(
    asig_osc_send *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const char *host,
    int port,
    const char *path,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from an effective server snapshot without registration.
 * @param self Uninitialized or destroyed stable storage; failure leaves it safe to destroy.
 * @param server Initialized server; subsequent changes do not reconfigure self.
 * @param input Borrowed readable stream of at least frames samples; owner outlives connection.
 * @param host Borrowed NUL-terminated host, copied on success; NULL selects localhost.
 * @param port Destination UDP port, 1 through 65535.
 * @param path Borrowed NUL-terminated OSC path beginning with /; copied on success.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return Same result and failure guarantees as asig_osc_send_init.
 */
asig_status asig_osc_send_init_from_server(
    asig_osc_send *self,
    const asig_server *server,
    const asig_stream *input,
    const char *host,
    int port,
    const char *path,
    const asig_allocator *allocator
);

/**
 * @brief Advance the counter and send sample zero when its interval is reached.
 * @param self Initialized sender with a live input owner; host serializes processing.
 * @return ASIG_OK or ASIG_IO_ERROR; failed sends still reset the counter.
 */
asig_status asig_osc_send_process(asig_osc_send *self);

/**
 * @brief Replace the borrowed input without resetting the counter.
 * @param self Initialized sender.
 * @param input Readable stream of at least bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_osc_send_set_input(asig_osc_send *self, const asig_stream *input);

/**
 * @brief Change the block interval without resetting elapsed count.
 * @param self Initialized sender.
 * @param blocks Positive number of processing blocks between send attempts.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves settings.
 */
asig_status asig_osc_send_set_buffer_rate(asig_osc_send *self, int blocks);

/**
 * @brief Unregister, close the destination and release copied strings.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_osc_send_destroy(asig_osc_send *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_OSC_SEND_H
