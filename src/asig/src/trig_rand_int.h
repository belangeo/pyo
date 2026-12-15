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

/** @file trig_rand_int.h
 * @brief Native TrigRandInt processing and ownership.
 */
#ifndef ASIG_TRIG_RAND_INT_H
#define ASIG_TRIG_RAND_INT_H

#include "object.h"
#include "random.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Pseudo-random integer generator.
 *
 * TrigRandInt generates a pseudo-random number integer number between 0 and `max` values each time it
 * receives a trigger in its `input` parameter. The value is kept until the next trigger.
 *
 * Owns TrigRandInt state; borrowed stream/RNG owners must outlive connections.
 */
typedef struct asig_trig_rand_int
{
    asig_object base; /**< Owned scheduling, output and arithmetic. */
    const asig_stream *input_stream; /**< Borrowed trigger/source block; owner must outlive connection. */
    asig_sample value; /**< Held value or most recently selected target, in signal units. */
    double max; /**< Scalar max control, sampled at processing precision. */
    const asig_stream *max_stream; /**< Optional borrowed audio max control. */
    uint32_t seed; /**< Owned fallback RNG word, initially one. */
    uint32_t *random_state; /**< Optional borrowed RNG word; serialize shared access. */
    void (*process)(struct asig_trig_rand_int *self); /**< Cached scalar/audio generation kernel. */
} asig_trig_rand_int;

/**
 * @brief Initialize an inactive, unregistered processor with default controls.
 * Defaults: maximum 100, held value zero. Initialization draws no words; reset_random draws an initial value.
 * Connect required input streams and configure required lists before processing. Serialize access with rendering.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive rate in Hz, snapshotted for processing and scheduling.
 * @param frames Positive fixed processing block length in samples.
 * @param allocator Copied callbacks or NULL for default; may point inside self. Context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_trig_rand_int_init(
    asig_trig_rand_int *self,
    double sample_rate,
    int frames,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from the effective server rate/block snapshot without registering the stream.
 * @param self Uninitialized or destroyed storage; failed initialization is safe to destroy.
 * @param server Initialized server whose effective configuration is copied; no ownership is taken.
 * @param allocator Copied callbacks or NULL for default; context must outlive self and may point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_trig_rand_int_init_from_server(
    asig_trig_rand_int *self,
    const asig_server *server,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release owned buffers; borrowed providers remain unchanged.
 * @param self Initialized, zero-initialized or destroyed object; NULL is accepted.
 */
void asig_trig_rand_int_destroy(asig_trig_rand_int *self);

/**
 * @brief Render one complete block and apply current output arithmetic.
 * Events are exact samples equal to one. Rendering allocates no storage. No host callback is invoked.
 * @param self Initialized object with live compatible connections; serialize edits with processing.
 */
void asig_trig_rand_int_process(asig_trig_rand_int *self);

/**
 * @brief Replace the input connection or scalar control without resetting history.
 * @param self Initialized processor; serialize edits with rendering.
 * @param value Ignored for a required source connection.
 * @param source Required borrowed stream with at least base.bufsize samples.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves existing state.
 */
asig_status asig_trig_rand_int_set_input(asig_trig_rand_int *self, double value, const asig_stream *source);

/**
 * @brief Replace the max connection or scalar control without resetting history.
 * @param self Initialized processor; serialize edits with rendering.
 * @param value Finite scalar control; used when source is NULL. Signal amplitude or distribution bound.
 * @param source Optional borrowed compatible control; NULL selects the scalar. Keep provider alive until replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves existing state.
 */
asig_status asig_trig_rand_int_set_max(asig_trig_rand_int *self, double value, const asig_stream *source);

/**
 * @brief Select a shared RNG word without consuming it.
 * @param self Initialized processor; serialize RNG access.
 * @param state Borrowed initialized state word, or NULL for the owned fallback; owner must outlive connection.
 */
void asig_trig_rand_int_set_random_state(asig_trig_rand_int *self, uint32_t *state);

/**
 * @brief Draw the initial held integer from the first configured maximum sample.
 * @param self Initialized processor with a compatible input and optional maximum control.
 */
void asig_trig_rand_int_reset_random(asig_trig_rand_int *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_TRIG_RAND_INT_H
