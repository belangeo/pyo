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

/** @file compare.h
 * @brief Native Compare processing.
 */
#ifndef ASIG_COMPARE_H
#define ASIG_COMPARE_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Comparison object.
 *
 * Evaluates a comparison between an audio signal and a number or between two audio signals. The output
 * is 1.0 when the comparison is true and 0.0 otherwise.
 *
 * Comparison defaults to less-than against zero. Approximate equality includes both +/-0.0001 endpoints;
 * approximate inequality includes those endpoints too.
 * Initialize before use, retain connected providers, and serialize edits with rendering.
 *
 * Owns Compare processing state and buffers.
 */
typedef struct asig_compare
{
    asig_object base; /**< Owned scheduling, arithmetic and output storage. */
    const asig_stream *input_stream; /**< Borrowed input; provider must outlive its connection. */
    double comp; /**< Scalar control before sample conversion. */
    const asig_stream *comp_stream; /**< Optional borrowed audio control. */
    int mode; /**< Comparison operator ID, zero through five. */
    asig_sample (*compare_func_ptr)(asig_sample input, asig_sample comparison); /**< Cached comparison predicate. */
    void (*process)(struct asig_compare *self); /**< Cached numerical kernel. */
} asig_compare;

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
asig_status asig_compare_init(asig_compare *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Snapshot effective server configuration without registering the stream.
 * @param self Uninitialized or destroyed object; failed initialization is safe to destroy.
 * @param server Initialized borrowed server; effective rate/block length are copied.
 * @param allocator Copied callbacks or NULL for default; context remains host-owned and must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_compare_init_from_server(
    asig_compare *self,
    const asig_server *server,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release owned buffers, leaving borrowed providers untouched.
 * @param self Initialized, zero-initialized or destroyed object; NULL is accepted.
 */
void asig_compare_destroy(asig_compare *self);

/**
 * @brief Process the configured output block without allocating.
 * Uses cached numerical and output-arithmetic dispatch; no host callbacks are invoked.
 * @param self Initialized processor with live compatible providers; serialize access with edits.
 */
void asig_compare_process(asig_compare *self);

/**
 * @brief Replace the input control or connection without resetting history.
 * @param self Initialized processor with serialized access.
 * @param value Ignored for a required stream.
 * @param source Required borrowed stream of at least base.bufsize samples; retain its provider until replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current configuration.
 */
asig_status asig_compare_set_input(asig_compare *self, double value, const asig_stream *source);

/**
 * @brief Replace the comp control or connection without resetting history.
 * @param self Initialized processor with serialized access.
 * @param value Scalar signal/control value, selected when source is NULL; nonfinite values follow numerical sample
 * rules.
 * @param source Optional borrowed stream of at least base.bufsize samples; retain its provider until replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current configuration.
 */
asig_status asig_compare_set_comp(asig_compare *self, double value, const asig_stream *source);

/**
 * @brief Select cached numerical dispatch while retaining previous samples/state.
 * @param self Initialized processor with serialized access.
 * @param mode Operator ID: 0 <, 1 <=, 2 >, 3 >=, 4 approximate ==, 5 approximate !=.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current configuration.
 */
asig_status asig_compare_set_mode(asig_compare *self, int mode);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_COMPARE_H
