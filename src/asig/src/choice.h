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

/** @file choice.h
 * @brief Choice native generator.
 */
#ifndef ASIG_CHOICE_H
#define ASIG_CHOICE_H

#include "object.h"
#include "server.h"
#include "random.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Periodically choose a new value from a user list.
 *
 * Choice chooses a new value from a predefined list of floats `choice` at a frequency specified by
 * `freq` parameter. Choice will hold chosen value until next generation.
 *
 * Keep initialized storage stationary and serialize rendering, edits and shared RNG access.
 * Initialization leaves the stream inactive and unregistered. Processing allocates nothing and
 * calls no host code. Connected source/RNG owners must outlive their connections; stop/play retains
 * generator history until explicitly reset.
 *
 * Choice with owned output/state and borrowed live audio controls.
 */
typedef struct asig_choice
{
    asig_object base; /**< Owned audio buffer, arithmetic and scheduler. */
    double freq; /**< Scalar parameter before sample conversion. */
    const asig_stream *freq_stream; /**< Borrowed optional audio control. */
    int ch_size; /**< Number of copied candidate values. */
    asig_sample *choice; /**< Owned snapshot of candidate values. */
    asig_sample value; /**< Current held value or interpolation target. */
    asig_sample time; /**< Polling phase, advanced before checking for one wrap per sample. */
    uint32_t seed; /**< Owned fallback RNG word, initialized to one. */
    uint32_t *random_state; /**< Optional borrowed shared RNG word. */
    void (*process)(struct asig_choice *self); /**< Cached scalar/audio generation kernel. */
} asig_choice;

/**
 * @brief Initialize fixed-rate audio state and default controls; failure leaves storage safe to destroy.
 * Defaults: freq=1. Candidate values are copied; later caller edits require set_choice.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive sample rate in Hz.
 * @param frames Positive block length in samples.
 * @param values Nonempty readable array of finite samples, copied before return; need not outlive this call.
 * @param count Positive candidate count fitting int and allocation products.
 * @param random_state Optional borrowed shared RNG word, kept alive while connected; NULL selects the owned fallback word.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY. Failed initialization consumes no shared RNG words.
 */
asig_status asig_choice_init(
    asig_choice *self,
    double sample_rate,
    int frames,
    const asig_sample *values,
    size_t count,
    uint32_t *random_state,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from the effective server rate/block snapshot without registering the object.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param server Initialized server whose effective rate and block size are copied.
 * @param values Nonempty readable array of finite samples, copied before return; need not outlive this call.
 * @param count Positive candidate count fitting int and allocation products.
 * @param random_state Optional borrowed shared RNG word, kept alive while connected; NULL selects the owned fallback word.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY. Failed initialization consumes no shared RNG words.
 */
asig_status asig_choice_init_from_server(
    asig_choice *self,
    const asig_server *server,
    const asig_sample *values,
    size_t count,
    uint32_t *random_state,
    const asig_allocator *allocator
);

/**
 * @brief Generate a block and apply configured arithmetic without allocation or host callbacks.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 */
void asig_choice_process(asig_choice *self);

/**
 * @brief Unregister and release owned buffers after consumers disconnect.
 * @param self Initialized, zeroed or destroyed storage; NULL/repeated calls are accepted.
 */
void asig_choice_destroy(asig_choice *self);

/**
 * @brief Select scalar or sample-rate control without resetting generator history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param value Polling frequency in Hz; one wrap/update at most per sample, including rates above sample_rate. Finite sample-representable scalar, used only when source is NULL.
 * @param source Optional borrowed readable audio control of at least base.bufsize samples; keep provider alive until disconnected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous settings and RNG state.
 */
asig_status asig_choice_set_freq(asig_choice *self, double value, const asig_stream *source);

/**
 * @brief Replace the RNG connection without drawing or resetting history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param state Optional borrowed shared word; NULL restores the owned fallback state without reseeding it.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous settings and RNG state.
 */
asig_status asig_choice_set_random_state(asig_choice *self, uint32_t *state);

/**
 * @brief Restore constructor timing and generator history using the current controls, without RNG draws.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 */
void asig_choice_reset(asig_choice *self);

/**
 * @brief Atomically replace the copied candidates; held value and polling phase remain unchanged.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param values Nonempty readable array of finite samples, copied before return; need not outlive this call.
 * @param count Positive candidate count fitting int and allocation products.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure preserves the previous settings and RNG state.
 */
asig_status asig_choice_set_choice(asig_choice *self, const asig_sample *values, size_t count);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_CHOICE_H
