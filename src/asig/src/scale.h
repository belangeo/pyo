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

/** @file scale.h
 * @brief Native Scale processing.
 */
#ifndef ASIG_SCALE_H
#define ASIG_SCALE_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Maps an input range of audio values to an output range.
 *
 * Scale maps an input range of audio values to an output range. The ranges can be specified with `min`
 * and `max` reversed for invert-mapping. If specified, the mapping can also be exponential.
 *
 * Each audio control reads sample zero once per block. Defaults map [0,1] to [0,1] with exponent one. Reversed
 * ranges reverse direction; degenerate input ranges emit ordered out_min, and negative exponents clamp to zero.
 * Initialize before use, retain connected providers, and serialize edits with rendering.
 *
 * Owns Scale processing state and buffers.
 */
typedef struct asig_scale
{
    asig_object base; /**< Owned scheduling, arithmetic and output storage. */
    const asig_stream *input_stream; /**< Borrowed input; provider must outlive its connection. */
    double in_min; /**< Scalar control before sample conversion. */
    const asig_stream *in_min_stream; /**< Optional borrowed audio control. */
    double in_max; /**< Scalar control before sample conversion. */
    const asig_stream *in_max_stream; /**< Optional borrowed audio control. */
    double out_min; /**< Scalar control before sample conversion. */
    const asig_stream *out_min_stream; /**< Optional borrowed audio control. */
    double out_max; /**< Scalar control before sample conversion. */
    const asig_stream *out_max_stream; /**< Optional borrowed audio control. */
    double exp; /**< Scalar control before sample conversion. */
    const asig_stream *exp_stream; /**< Optional borrowed audio control. */
    void (*process)(struct asig_scale *self); /**< Cached numerical kernel. */
} asig_scale;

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
asig_status asig_scale_init(asig_scale *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Snapshot effective server configuration without registering the stream.
 * @param self Uninitialized or destroyed object; failed initialization is safe to destroy.
 * @param server Initialized borrowed server; effective rate/block length are copied.
 * @param allocator Copied callbacks or NULL for default; context remains host-owned and must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_scale_init_from_server(asig_scale *self, const asig_server *server, const asig_allocator *allocator);

/**
 * @brief Unregister and release owned buffers, leaving borrowed providers untouched.
 * @param self Initialized, zero-initialized or destroyed object; NULL is accepted.
 */
void asig_scale_destroy(asig_scale *self);

/**
 * @brief Process the configured output block without allocating.
 * Uses cached numerical and output-arithmetic dispatch; no host callbacks are invoked.
 * @param self Initialized processor with live compatible providers; serialize access with edits.
 */
void asig_scale_process(asig_scale *self);

/**
 * @brief Replace the input control or connection without resetting history.
 * @param self Initialized processor with serialized access.
 * @param value Ignored for a required stream.
 * @param source Required borrowed stream of at least base.bufsize samples; retain its provider until replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current configuration.
 */
asig_status asig_scale_set_input(asig_scale *self, double value, const asig_stream *source);

/**
 * @brief Replace the in_min control or connection without resetting history.
 * @param self Initialized processor with serialized access.
 * @param value Scalar signal/control value, selected when source is NULL; nonfinite values follow numerical sample
 * rules.
 * @param source Optional borrowed stream of at least base.bufsize samples; retain its provider until replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current configuration.
 */
asig_status asig_scale_set_in_min(asig_scale *self, double value, const asig_stream *source);

/**
 * @brief Replace the in_max control or connection without resetting history.
 * @param self Initialized processor with serialized access.
 * @param value Scalar signal/control value, selected when source is NULL; nonfinite values follow numerical sample
 * rules.
 * @param source Optional borrowed stream of at least base.bufsize samples; retain its provider until replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current configuration.
 */
asig_status asig_scale_set_in_max(asig_scale *self, double value, const asig_stream *source);

/**
 * @brief Replace the out_min control or connection without resetting history.
 * @param self Initialized processor with serialized access.
 * @param value Scalar signal/control value, selected when source is NULL; nonfinite values follow numerical sample
 * rules.
 * @param source Optional borrowed stream of at least base.bufsize samples; retain its provider until replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current configuration.
 */
asig_status asig_scale_set_out_min(asig_scale *self, double value, const asig_stream *source);

/**
 * @brief Replace the out_max control or connection without resetting history.
 * @param self Initialized processor with serialized access.
 * @param value Scalar signal/control value, selected when source is NULL; nonfinite values follow numerical sample
 * rules.
 * @param source Optional borrowed stream of at least base.bufsize samples; retain its provider until replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current configuration.
 */
asig_status asig_scale_set_out_max(asig_scale *self, double value, const asig_stream *source);

/**
 * @brief Replace the exp control or connection without resetting history.
 * @param self Initialized processor with serialized access.
 * @param value Scalar signal/control value, selected when source is NULL; nonfinite values follow numerical sample
 * rules.
 * @param source Optional borrowed stream of at least base.bufsize samples; retain its provider until replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current configuration.
 */
asig_status asig_scale_set_exp(asig_scale *self, double value, const asig_stream *source);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_SCALE_H
