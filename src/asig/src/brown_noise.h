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

/** @file brown_noise.h
 * @brief Brown noise with a 20 Hz low-pass and gain compensation.
 */
#ifndef ASIG_BROWN_NOISE_H
#define ASIG_BROWN_NOISE_H

#include "object.h"
#include "server.h"
#include "random.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief A brown noise generator.
 *
 * The spectrum of a brown noise has a power density which decreases 6 dB per octave with increasing
 * frequency (density proportional to 1/f^2).
 *
 * Keep initialized storage stable; serialize all edits, rendering and shared RNG access.
 * RNG and arithmetic source owners outlive their connections. Stop/play retains all history.
 * Initialization consumes no random draws and leaves the stream inactive and unregistered.
 * Each generated sample consumes one shared random word when connected. The cutoff is fixed at 20 Hz;
 * output has a gain of 20. Extreme rates that overflow the coefficient calculation can yield NaN output.
 *
 * Brown noise with retained low-pass history and a borrowed shared RNG word.
 */
typedef struct asig_brown_noise
{
    asig_object base; /**< Owned output, arithmetic, scheduling and configuration snapshot. */
    uint32_t *random_state; /**< Borrowed initialized RNG word; NULL supplies zero without draws. */
    asig_sample y1; /**< Retained low-pass output before gain compensation. */
    asig_sample coefficient; /**< Sample-precision low-pass coefficient fixed at initialization. */
} asig_brown_noise;

/**
 * @brief Initialize zero history and default arithmetic without consuming RNG words.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocation must fit size_t.
 * @param random_state Borrowed initialized RNG word, or NULL for zero uniform values; owner outlives connection.
 * @param allocator Allocator callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure consumes no draws.
 */
asig_status asig_brown_noise_init(
    asig_brown_noise *self,
    double sample_rate,
    int frames,
    uint32_t *random_state,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from effective server configuration without registering the stream or drawing random words.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; later configuration changes do not reconfigure self.
 * @param random_state Borrowed initialized RNG word, or NULL for zero uniform values; owner outlives connection.
 * @param allocator Allocator callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure consumes no draws.
 */
asig_status asig_brown_noise_init_from_server(
    asig_brown_noise *self,
    const asig_server *server,
    uint32_t *random_state,
    const asig_allocator *allocator
);

/**
 * @brief Generate one full block and apply configured arithmetic without allocation or host calls.
 * @param self Initialized generator with live RNG and arithmetic providers; serialize shared state access.
 */
void asig_brown_noise_process(asig_brown_noise *self);

/**
 * @brief Replace the borrowed RNG connection without drawing or resetting history.
 * @param self Initialized generator.
 * @param random_state Borrowed initialized RNG word; owner outlives connection. NULL supplies zero uniform values.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves the connection unchanged.
 */
asig_status asig_brown_noise_set_random_state(asig_brown_noise *self, uint32_t *random_state);

/**
 * @brief Unregister and release output storage; consumers must disconnect first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_brown_noise_destroy(asig_brown_noise *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_BROWN_NOISE_H
