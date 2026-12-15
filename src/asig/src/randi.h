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

/** @file randi.h
 * @brief Randi native generator.
 */
#ifndef ASIG_RANDI_H
#define ASIG_RANDI_H

#include "object.h"
#include "server.h"
#include "random.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Periodic pseudo-random generator with interpolation.
 *
 * Randi generates a pseudo-random number between `min` and `max` values at a frequency specified by
 * `freq` parameter. Randi will produce straight-line interpolation between current number and the next.
 *
 * Keep initialized storage stationary and serialize rendering, edits and shared RNG access.
 * Initialization leaves the stream inactive and unregistered. Processing allocates nothing and
 * calls no host code. Connected source/RNG owners must outlive their connections; stop/play retains
 * generator history until explicitly reset.
 *
 * Randi with owned output/state and borrowed live audio controls.
 */
typedef struct asig_randi
{
    asig_object base; /**< Owned audio buffer, arithmetic and scheduler. */
    double min; /**< Scalar parameter before sample conversion. */
    const asig_stream *min_stream; /**< Borrowed optional audio control. */
    double max; /**< Scalar parameter before sample conversion. */
    const asig_stream *max_stream; /**< Borrowed optional audio control. */
    double freq; /**< Scalar parameter before sample conversion. */
    const asig_stream *freq_stream; /**< Borrowed optional audio control. */
    asig_sample value; /**< Current held value or interpolation target. */
    asig_sample old_value; /**< Previous interpolation endpoint. */
    asig_sample diff; /**< Difference between the current and previous interpolation endpoints. */
    asig_sample time; /**< Polling phase, advanced before checking for one wrap per sample. */
    uint32_t seed; /**< Owned fallback RNG word, initialized to one. */
    uint32_t *random_state; /**< Optional borrowed shared RNG word. */
    void (*process)(struct asig_randi *self); /**< Cached scalar/audio generation kernel. */
} asig_randi;

/**
 * @brief Initialize fixed-rate audio state and default controls; failure leaves storage safe to destroy.
 * Defaults: min=0, max=1, freq=1.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive sample rate in Hz.
 * @param frames Positive block length in samples.
 * @param random_state Optional borrowed shared RNG word, kept alive while connected; NULL selects the owned fallback word.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY. Failed initialization consumes no shared RNG words.
 */
asig_status asig_randi_init(
    asig_randi *self,
    double sample_rate,
    int frames,
    uint32_t *random_state,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from the effective server rate/block snapshot without registering the object.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param server Initialized server whose effective rate and block size are copied.
 * @param random_state Optional borrowed shared RNG word, kept alive while connected; NULL selects the owned fallback word.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY. Failed initialization consumes no shared RNG words.
 */
asig_status asig_randi_init_from_server(
    asig_randi *self,
    const asig_server *server,
    uint32_t *random_state,
    const asig_allocator *allocator
);

/**
 * @brief Generate a block and apply configured arithmetic without allocation or host callbacks.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 */
void asig_randi_process(asig_randi *self);

/**
 * @brief Unregister and release owned buffers after consumers disconnect.
 * @param self Initialized, zeroed or destroyed storage; NULL/repeated calls are accepted.
 */
void asig_randi_destroy(asig_randi *self);

/**
 * @brief Select scalar or sample-rate control without resetting generator history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param value Lower random bound in output units. Finite sample-representable scalar, used only when source is NULL.
 * @param source Optional borrowed readable audio control of at least base.bufsize samples; keep provider alive until disconnected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous settings and RNG state.
 */
asig_status asig_randi_set_min(asig_randi *self, double value, const asig_stream *source);

/**
 * @brief Select scalar or sample-rate control without resetting generator history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param value Upper random bound in output units. Finite sample-representable scalar, used only when source is NULL.
 * @param source Optional borrowed readable audio control of at least base.bufsize samples; keep provider alive until disconnected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous settings and RNG state.
 */
asig_status asig_randi_set_max(asig_randi *self, double value, const asig_stream *source);

/**
 * @brief Select scalar or sample-rate control without resetting generator history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param value Polling frequency in Hz; one wrap/update at most per sample, including rates above sample_rate. Finite sample-representable scalar, used only when source is NULL.
 * @param source Optional borrowed readable audio control of at least base.bufsize samples; keep provider alive until disconnected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous settings and RNG state.
 */
asig_status asig_randi_set_freq(asig_randi *self, double value, const asig_stream *source);

/**
 * @brief Replace the RNG connection without drawing or resetting history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param state Optional borrowed shared word; NULL restores the owned fallback state without reseeding it.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous settings and RNG state.
 */
asig_status asig_randi_set_random_state(asig_randi *self, uint32_t *state);

/**
 * @brief Restore constructor timing and generator history using the current controls, without RNG draws.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 */
void asig_randi_reset(asig_randi *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_RANDI_H
