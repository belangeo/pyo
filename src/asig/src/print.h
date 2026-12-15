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

/** @file print.h
 * @brief Native Print processing.
 */
#ifndef ASIG_PRINT_H
#define ASIG_PRINT_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Report one selected sample synchronously.
 * @param object Borrowed opaque host owner, kept live until reporting returns.
 * @param value Selected sample value, unchanged by output arithmetic.
 */
typedef void (*asig_print_reporter)(void *object, asig_sample value);

/**
 * @brief Print an audio signal's current value.
 *
 * Reports on changes exceeding 0.00001 or an elapsed interval of 0.25 seconds by default. The output is silent. The
 * synchronous reporter may change controls; keep cached input storage and the object alive until processing
 * returns.
 * Initialize before use, retain connected providers, and serialize edits with rendering.
 *
 * Owns Print processing state and buffers.
 */
typedef struct asig_print
{
    asig_object base; /**< Owned scheduling, arithmetic and output storage. */
    const asig_stream *input_stream; /**< Borrowed input; provider must outlive its connection. */
    int method; /**< Reporting mode: interval (0) or changes (1), initially 0. */
    asig_sample last_value; /**< Last reported value, initially -99999. */
    asig_sample time; /**< Reporting interval in seconds, initially 0.25. */
    asig_sample current_time; /**< Elapsed interval time in seconds, initially zero. */
    asig_sample sample_to_sec; /**< One sample duration in seconds, rounded to sample precision. */
    asig_print_reporter reporter; /**< Optional explicit host reporting callback. */
    void *object; /**< Borrowed opaque reporter owner. */
    void (*process)(struct asig_print *self); /**< Cached numerical kernel. */
} asig_print;

/**
 * @brief Initialize an inactive, unregistered utility processor.
 * Connect required providers before processing. Hosts serialize rendering and edits.
 * @param self Uninitialized or destroyed object; failure is safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive output processing rate in Hz.
 * @param frames Positive fixed output block length in samples.
 * @param allocator Copied allocator or NULL for default; may point inside self. Keep context alive until
 * destruction.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_print_init(asig_print *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Snapshot effective server configuration without registering the stream.
 * @param self Uninitialized or destroyed object; failed initialization is safe to destroy.
 * @param server Initialized borrowed server; effective rate/block length are copied.
 * @param allocator Copied callbacks or NULL for default; context remains host-owned and must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_print_init_from_server(asig_print *self, const asig_server *server, const asig_allocator *allocator);

/**
 * @brief Unregister and release owned buffers, leaving borrowed providers untouched.
 * @param self Initialized, zero-initialized or destroyed object; NULL is accepted.
 */
void asig_print_destroy(asig_print *self);

/**
 * @brief Process the configured output block without allocating.
 * Uses an explicit synchronous host reporter and produces silence.
 * @param self Initialized processor with live compatible providers; serialize access with edits.
 */
void asig_print_process(asig_print *self);

/**
 * @brief Replace the input control or connection without resetting history.
 * @param self Initialized processor with serialized access.
 * @param value Ignored for a required stream.
 * @param source Required borrowed stream of at least base.bufsize samples; retain its provider until replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current configuration.
 */
asig_status asig_print_set_input(asig_print *self, double value, const asig_stream *source);

/**
 * @brief Select cached numerical dispatch while retaining previous samples/state.
 * @param self Initialized processor with serialized access.
 * @param mode Zero reports by interval, one on changes; other values normalize to zero.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current configuration.
 */
asig_status asig_print_set_method(asig_print *self, int mode);

/**
 * @brief Change reporting interval without resetting the current interval clock.
 * @param self Initialized processor.
 * @param seconds Finite seconds; nonpositive intervals report every sample.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current configuration.
 */
asig_status asig_print_set_interval(asig_print *self, asig_sample seconds);

/**
 * @brief Replace synchronous host reporting and its opaque owner.
 * @param self Initialized processor.
 * @param reporter Callback or NULL to disable reporting while clocks/state still advance.
 * @param object Borrowed owner passed unchanged; NULL is valid if reporter accepts it. Keep replaced input storage
 * live until processing returns.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current configuration.
 */
asig_status asig_print_set_reporter(asig_print *self, asig_print_reporter reporter, void *object);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_PRINT_H
