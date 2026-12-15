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

/** @file urn.h
 * @brief Urn native generator.
 */
#ifndef ASIG_URN_H
#define ASIG_URN_H

#include "object.h"
#include "server.h"
#include "random.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Periodic pseudo-random integer generator without duplicates.
 *
 * Urn generates a pseudo-random integer number between 0 and `max` values at a frequency specified by
 * `freq` parameter. Urn will hold generated value until the next generation. Urn works like RandInt,
 * except that it keeps track of each number which has been generated. After all numbers have been
 * outputed, the pool is reseted and the object send a trigger signal.
 *
 * Keep initialized storage stationary and serialize rendering, edits and shared RNG access.
 * Initialization leaves the stream inactive and unregistered. Processing allocates nothing and
 * calls no host code. Connected source/RNG owners must outlive their connections; stop/play retains
 * generator history until explicitly reset.
 *
 * Urn with owned output/state and borrowed live audio controls.
 */
typedef struct asig_urn
{
    asig_object base; /**< Owned audio buffer, arithmetic and scheduler. */
    double freq; /**< Scalar parameter before sample conversion. */
    const asig_stream *freq_stream; /**< Borrowed optional audio control. */
    int *list; /**< Owned pool storage; its first length elements remain available. */
    int max; /**< Prepared integer pool size. */
    int length; /**< Number of unconsumed pool entries. */
    int last_value; /**< Index excluded from the first draw after refill, or -1 thereafter. */
    asig_sample value; /**< Current held value or interpolation target. */
    asig_sample time; /**< Polling phase, advanced before checking for one wrap per sample. */
    asig_sample *trigs_buffer; /**< Owned block of completion pulses, written before output arithmetic. */
    uint32_t seed; /**< Owned fallback RNG word, initialized to one. */
    uint32_t *random_state; /**< Optional borrowed shared RNG word. */
    asig_stream trigger; /**< Unscheduled descriptor over the owned completion pulse buffer. */
    void (*process)(struct asig_urn *self); /**< Cached scalar/audio generation kernel. */
} asig_urn;

/**
 * @brief Initialize fixed-rate audio state and default controls; failure leaves storage safe to destroy.
 * Defaults: freq=1. Completion pulses use a separate unscheduled stream and bypass output arithmetic.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive sample rate in Hz.
 * @param frames Positive block length in samples.
 * @param maximum Pool size at least two, fitting int and allocation products; values lie in [0,maximum-1].
 * @param random_state Optional borrowed shared RNG word, kept alive while connected; NULL selects the owned fallback word.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY. Failed initialization consumes no shared RNG words.
 */
asig_status asig_urn_init(
    asig_urn *self,
    double sample_rate,
    int frames,
    int maximum,
    uint32_t *random_state,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from the effective server rate/block snapshot without registering the object.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param server Initialized server whose effective rate and block size are copied.
 * @param maximum Pool size at least two, fitting int and allocation products; values lie in [0,maximum-1].
 * @param random_state Optional borrowed shared RNG word, kept alive while connected; NULL selects the owned fallback word.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY. Failed initialization consumes no shared RNG words.
 */
asig_status asig_urn_init_from_server(
    asig_urn *self,
    const asig_server *server,
    int maximum,
    uint32_t *random_state,
    const asig_allocator *allocator
);

/**
 * @brief Generate a block and apply configured arithmetic without allocation or host callbacks.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 */
void asig_urn_process(asig_urn *self);

/**
 * @brief Unregister and release owned buffers after consumers disconnect.
 * @param self Initialized, zeroed or destroyed storage; NULL/repeated calls are accepted.
 */
void asig_urn_destroy(asig_urn *self);

/**
 * @brief Select scalar or sample-rate control without resetting generator history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param value Polling frequency in Hz; one wrap/update at most per sample, including rates above sample_rate. Finite sample-representable scalar, used only when source is NULL.
 * @param source Optional borrowed readable audio control of at least base.bufsize samples; keep provider alive until disconnected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous settings and RNG state.
 */
asig_status asig_urn_set_freq(asig_urn *self, double value, const asig_stream *source);

/**
 * @brief Replace the RNG connection without drawing or resetting history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param state Optional borrowed shared word; NULL restores the owned fallback state without reseeding it.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous settings and RNG state.
 */
asig_status asig_urn_set_random_state(asig_urn *self, uint32_t *state);

/**
 * @brief Restore constructor timing and generator history using the current controls, without RNG draws.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 */
void asig_urn_reset(asig_urn *self);

/**
 * @brief Prepare and refill a new pool without changing held value or polling phase.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param maximum Pool size at least two; failure preserves the previous pool, output and RNG state.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure preserves the previous settings and RNG state.
 */
asig_status asig_urn_set_max(asig_urn *self, int maximum);

/**
 * @brief Read the completion pulse block without advancing generation.
 * @param self Initialized urn, or NULL; retain it while reading the borrowed descriptor.
 * @return Borrowed descriptor, or NULL when self is NULL; valid until producer destruction.
 */
const asig_stream *asig_urn_get_trigger(const asig_urn *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_URN_H
