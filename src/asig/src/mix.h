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

/** @file mix.h
 * @brief Ordered summing of prepared audio stream connections with output arithmetic.
 */
#ifndef ASIG_MIX_H
#define ASIG_MIX_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Mix audio streams by summing them into one output.
 *
 * Hosts can use multiple summing objects to distribute inputs across an arbitrary number of outputs.
 *
 * Keep initialized storage stable and serialize processing, source edits and destruction. Providers
 * outlive their connections. Input order and duplicates are significant. An empty list produces zero
 * before output arithmetic. A complete sum precedes output writes, so self-references read the previous
 * output block. Stream data edits remain live; membership changes require set_inputs. Use the base
 * object's arithmetic and scheduling APIs. Rate and block length are fixed at initialization.
 *
 * Owned summing processor with a copied list of borrowed input stream descriptors.
 */
typedef struct
{
    asig_object base; /**< Owned output, scheduling, fixed configuration and cached arithmetic. */
    const asig_stream **inputs; /**< Owned pointer-array snapshot; pointed-to streams remain borrowed. */
    size_t input_count; /**< Prepared input count, from zero through INT_MAX. */
    asig_sample *scratch; /**< Owned full-block sum, disjoint from output and borrowed inputs. */
} asig_mix;

/**
 * @brief Initialize an inactive, unregistered summing processor with identity arithmetic.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocation products must fit size_t.
 * @param inputs Readable array of input_count readable stream descriptors with at least frames samples;
 *     may be NULL when input_count is zero. Stream owners outlive their connections. The array is copied.
 * @param input_count Count from zero through INT_MAX; pointer-array allocation must fit size_t.
 * @param allocator Callbacks to copy, or NULL for defaults; context outlives self. Descriptor may point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; the caller's input array may be released on return.
 */
asig_status asig_mix_init(
    asig_mix *self,
    double sample_rate,
    int frames,
    const asig_stream *const *inputs,
    size_t input_count,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registering the summing processor.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; later configuration changes do not reconfigure self.
 * @param inputs Readable array of input_count borrowed streams of at least the effective block length;
 *     may be NULL for zero inputs. Owners outlive connections; the pointer array is copied.
 * @param input_count Count from zero through INT_MAX; pointer-array allocation must fit size_t.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_mix_init_from_server(
    asig_mix *self,
    const asig_server *server,
    const asig_stream *const *inputs,
    size_t input_count,
    const asig_allocator *allocator
);

/**
 * @brief Sum one complete block in prepared source order, then apply cached output arithmetic.
 * @param self Initialized processor with live providers. No allocation or host callbacks occur;
 *     serialize processing with all edits. Output aliases are read before the new output is written.
 */
void asig_mix_process(asig_mix *self);

/**
 * @brief Prepare a replacement input pointer list without changing arithmetic or scheduling.
 * @param self Initialized processor.
 * @param inputs Readable array of input_count borrowed streams with at least base.bufsize samples;
 *     may be NULL for zero inputs. Owners outlive connections; the array is copied before committing.
 * @param input_count Count from zero through INT_MAX; pointer-array allocation must fit size_t.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure preserves the previous connections.
 */
asig_status asig_mix_set_inputs(asig_mix *self, const asig_stream *const *inputs, size_t input_count);

/**
 * @brief Unregister and release output, sum storage and pointer-array storage; providers remain unchanged.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_mix_destroy(asig_mix *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_MIX_H
