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

/** @file noise.h
 * @brief White noise with shared uniform or private 16-bit generation.
 */
#ifndef ASIG_NOISE_H
#define ASIG_NOISE_H

#include "object.h"
#include "server.h"
#include "random.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief A white noise generator.
 *
 * White noise with selectable shared or private random generation.
 *
 * Keep initialized storage stable; serialize all edits, rendering and shared RNG access.
 * RNG and arithmetic source owners outlive their connections. Stop/play retains all history.
 * Initialization selects shared uniform generation without drawing and leaves the stream inactive and unregistered.
 * Each uniform sample consumes one shared word; cheap generation advances only the private seed.
 */
typedef struct asig_noise
{
    asig_object base; /**< Owned output, arithmetic, scheduling and configuration snapshot. */
    uint32_t *random_state; /**< Borrowed initialized RNG word; NULL supplies zero without draws. */
    void (*process)(struct asig_noise *self); /**< Cached generation kernel. */
    uint32_t seed; /**< Private cheap-generator word; recurrence retains its low 16 bits. */
    int type; /**< Zero for shared uniform draws, one for the private generator. */
} asig_noise;

/**
 * @brief Initialize zero history and default arithmetic without consuming RNG words.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocation must fit size_t.
 * @param random_state Borrowed initialized RNG word, or NULL for zero uniform values; owner outlives connection.
 * @param seed Initial private generator word; it is not drawn from random_state.
 * @param allocator Allocator callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure consumes no draws.
 */
asig_status asig_noise_init(
    asig_noise *self,
    double sample_rate,
    int frames,
    uint32_t *random_state,
    uint32_t seed,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from effective server configuration without registering the stream or drawing random words.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; later configuration changes do not reconfigure self.
 * @param random_state Borrowed initialized RNG word, or NULL for zero uniform values; owner outlives connection.
 * @param seed Initial private generator word; it is not drawn from random_state.
 * @param allocator Allocator callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure consumes no draws.
 */
asig_status asig_noise_init_from_server(
    asig_noise *self,
    const asig_server *server,
    uint32_t *random_state,
    uint32_t seed,
    const asig_allocator *allocator
);

/**
 * @brief Generate one full block and apply configured arithmetic without allocation or host calls.
 * @param self Initialized generator with live RNG and arithmetic providers; serialize shared state access.
 */
void asig_noise_process(asig_noise *self);

/**
 * @brief Replace the borrowed RNG connection without drawing or resetting history.
 * @param self Initialized generator.
 * @param random_state Borrowed initialized RNG word; owner outlives connection. NULL supplies zero uniform values.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the connection unchanged.
 */
asig_status asig_noise_set_random_state(asig_noise *self, uint32_t *random_state);

/**
 * @brief Unregister and release output storage; consumers must disconnect first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_noise_destroy(asig_noise *self);

/**
 * @brief Select a generation algorithm without changing either random state.
 * @param self Initialized generator.
 * @param type Zero for shared uniform draws in [-0.99,0.99], one for a private 16-bit recurrence in [-1,1).
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves type and kernel unchanged.
 */
asig_status asig_noise_set_type(asig_noise *self, int type);

/**
 * @brief Replace the private cheap-generator word without drawing shared random words.
 * @param self Initialized generator.
 * @param seed Initial word; the next recurrence retains its low 16 bits.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the word unchanged.
 */
asig_status asig_noise_set_seed(asig_noise *self, uint32_t seed);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_NOISE_H
