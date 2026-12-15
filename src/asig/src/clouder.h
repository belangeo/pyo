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

/** @file clouder.h
 * @brief Round-robin random trigger cloud with explicit RNG state.
 */
#ifndef ASIG_CLOUDER_H
#define ASIG_CLOUDER_H

#include "multi_output.h"
#include "server.h"
#include "random.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Generates random triggers.
 *
 * Generates random triggers with control over the generation density.
 *
 * A trigger is an audio signal with a value of 1 surrounded by 0s.
 *
 * The host starts the Cloud; initialization does not start it.
 *
 * Keep initialized storage stable and serialize edits, processing and destruction. Borrowed source and RNG
 * owners outlive their connections. Processing allocates nothing and calls no host callbacks.
 * Density is clipped to [0, sample_rate] then halved before each random comparison, with one RNG draw
 * per processed sample. Each success advances the round-robin voice. Initial scalar density is 10 events
 * per second. Negative/NaN density emits no events; positive infinity clips to sample_rate.
 *
 * Round-robin random trigger cloud with explicit RNG state.
 */
typedef struct asig_clouder
{
    asig_multi_output base; /**< Owned configuration, scheduling and output storage. */
    void (*kernel)(struct asig_clouder *self); /**< Cached numerical kernel. */
    double density; /**< Scalar density in events per second, initially ten. */
    const asig_stream *density_stream; /**< Optional borrowed audio-rate control. */
    int poly; /**< Fixed positive round-robin voice count. */
    int voice_count; /**< Next round-robin voice index. */
    asig_sample *buffer_streams; /**< Pulse-plane alias into owned base.samples; poly channel-major blocks. */
    uint32_t random_seed; /**< Private fallback RNG state. */
    uint32_t *random_state; /**< Borrowed shared state or private fallback. */
} asig_clouder;

/**
 * @brief Initialize inactive, unregistered native storage; configuration remains fixed.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocation products must fit size_t.
 * @param poly Positive voice count; poly * frames and all plane allocation products must fit int/size_t.
 * @param random_state Borrowed initialized shared RNG state, or NULL for private state seeded with one; serialize draws.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_clouder_init(
    asig_clouder *self,
    double sample_rate,
    int frames,
    int poly,
    uint32_t *random_state,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registering outputs.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param server Initialized server; effective rate/block length are snapshotted and later changes do not reconfigure self.
 * @param poly Positive voice count; poly * frames and all plane allocation products must fit int/size_t.
 * @param random_state Borrowed initialized shared RNG state, or NULL for private state seeded with one; serialize draws.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_clouder_init_from_server(
    asig_clouder *self,
    const asig_server *server,
    int poly,
    uint32_t *random_state,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation or host callbacks; component views do not advance the producer.
 * @param self Initialized object with live providers; serialize all access.
 */
void asig_clouder_process(asig_clouder *self);

/**
 * @brief Unregister and free owned storage; disconnect borrowed output consumers first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_clouder_destroy(asig_clouder *self);

/**
 * @brief Replace a scalar/audio control transactionally without resetting clock progress.
 * @param self Initialized object.
 * @param value Scalar density in events/second, clipped during rendering; ignored when source is non-NULL.
 * @param source Borrowed block of at least base.bufsize samples, or NULL for scalar mode; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves control and dispatch.
 */
asig_status asig_clouder_set_density(asig_clouder *self, double value, const asig_stream *source);

/**
 * @brief Borrow a stable raw component block without processing or consuming events.
 * @param self Initialized producer, or NULL; keep alive until every consumer disconnects.
 * @param component Zero for pulses.
 * @param channel Voice index from zero through poly - 1.
 * @return Borrowed descriptor, or NULL for invalid object/component/channel; descriptors remain stable until destruction.
 */
const asig_stream * asig_clouder_get_output(const asig_clouder *self, int component, int channel);

/**
 * @brief Connect serialized shared RNG state without advancing it.
 * @param self Initialized producer.
 * @param state Borrowed state word, or NULL to reconnect private state; owner outlives connection.
 */
void asig_clouder_set_random_state(asig_clouder *self, uint32_t *state);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_CLOUDER_H
