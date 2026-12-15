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

/** @file granulator.h
 * @brief Native Granulator state, resource connections and processing.
 */
#ifndef ASIG_GRANULATOR_H
#define ASIG_GRANULATOR_H

#include "object.h"
#include "table.h"
#include "server.h"
#include "random.h"
#include "interpolation.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Granular synthesis generator.
 *
 * Keep initialized storage at a stable address. Serialize processing, edits and shared RNG access.
 * Tables include an accessible guard sample. Providers and RNG state must outlive every connection.
 * Resource edits/resizes remain visible; out-of-range active grain reads return zero. Stop/play keeps history.
 *
 * Owned Granulator with borrowed live tables and controls.
 */
typedef struct asig_granulator
{
    asig_object base; /**< Owned scheduling, configuration and output storage. */
    void (*process)(struct asig_granulator *self); /**< Cached control-rate kernel. */
    const asig_table *table; /**< Borrowed live guarded resource. */
    const asig_table *env; /**< Borrowed live guarded resource. */
    double pitch; /**< Scalar pitch; initial value 1. */
    const asig_stream *pitch_stream; /**< Optional borrowed audio control. */
    double pos; /**< Scalar pos; initial value 0.0. */
    const asig_stream *pos_stream; /**< Optional borrowed audio control. */
    double dur; /**< Scalar dur; initial value 0.1. */
    const asig_stream *dur_stream; /**< Optional borrowed audio control. */
    int ngrains; /**< Persistent processing state. */
    asig_sample basedur; /**< Persistent processing state. */
    asig_sample pointer_pos; /**< Persistent processing state. */
    asig_sample *start_pos; /**< Persistent processing state. */
    asig_sample *gsize; /**< Persistent processing state. */
    asig_sample *gphase; /**< Persistent processing state. */
    asig_sample *lastppos; /**< Persistent processing state. */
    asig_sample sr_scale; /**< Persistent processing state. */
    uint32_t *random_state; /**< Borrowed shared RNG state; host serializes all accesses. */
    asig_sample *storage; /**< Owned sample-state allocation. */
} asig_granulator;

/**
 * @brief Initialize inactive, unregistered Granulator state with default scalar controls.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocation products must fit native limits.
 * @param table Borrowed initialized guarded table, at most INT_MAX / 4 samples; owner must outlive connection.
 * @param env Borrowed initialized guarded table, at most INT_MAX / 4 samples; owner must outlive connection.
 * @param grains Positive grain count; allocation products must fit native limits.
 * @param basedur Finite positive phase-cycle duration in seconds, stored at sample precision.
 * @param random_state Borrowed initialized shared state word; owner outlives connections. NULL disables phase jitter.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_granulator_init(
    asig_granulator *self,
    double sample_rate,
    int frames,
    const asig_table *table,
    const asig_table *env,
    int grains,
    asig_sample basedur,
    uint32_t *random_state,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registration.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param server Initialized server; later configuration changes do not reconfigure self.
 * @param table Borrowed initialized guarded table, at most INT_MAX / 4 samples; owner must outlive connection.
 * @param env Borrowed initialized guarded table, at most INT_MAX / 4 samples; owner must outlive connection.
 * @param grains Positive grain count; allocation products must fit native limits.
 * @param basedur Finite positive phase-cycle duration in seconds, stored at sample precision.
 * @param random_state Borrowed initialized shared state word; owner outlives connections. NULL disables phase jitter.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_granulator_init_from_server(
    asig_granulator *self,
    const asig_server *server,
    const asig_table *table,
    const asig_table *env,
    int grains,
    asig_sample basedur,
    uint32_t *random_state,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and free owned state; consumers must disconnect first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_granulator_destroy(asig_granulator *self);

/**
 * @brief Process one block with live resources and cached dispatch, without allocation.
 * @param self Initialized processor; hosts serialize processing, resource edits and RNG access.
 */
void asig_granulator_process(asig_granulator *self);

/**
 * @brief Replace a guarded resource without resetting active playback.
 * @param self Initialized processor.
 * @param table Borrowed valid guarded descriptor; its owner must outlive connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_granulator_set_table(asig_granulator *self, const asig_table *table);

/**
 * @brief Replace a guarded resource without resetting active playback.
 * @param self Initialized processor.
 * @param env Borrowed valid guarded descriptor; its owner must outlive connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_granulator_set_env(asig_granulator *self, const asig_table *env);

/**
 * @brief Connect a scalar or audio control while retaining playback state.
 * Pitch advances the phase each sample; position and duration latch when a grain wraps.
 * @param self Initialized processor.
 * @param value Playback ratio. Used only when source is NULL.
 * @param source Optional readable block of at least base.bufsize samples; provider must outlive connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_granulator_set_pitch(asig_granulator *self, double value, const asig_stream *source);

/**
 * @brief Connect a scalar or audio control while retaining playback state.
 * Pitch advances the phase each sample; position and duration latch when a grain wraps.
 * @param self Initialized processor.
 * @param value Starting position in table samples. Used only when source is NULL.
 * @param source Optional readable block of at least base.bufsize samples; provider must outlive connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_granulator_set_pos(asig_granulator *self, double value, const asig_stream *source);

/**
 * @brief Connect a scalar or audio control while retaining playback state.
 * Pitch advances the phase each sample; position and duration latch when a grain wraps.
 * @param self Initialized processor.
 * @param value Grain/loop duration in seconds. Used only when source is NULL.
 * @param source Optional readable block of at least base.bufsize samples; provider must outlive connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_granulator_set_dur(asig_granulator *self, double value, const asig_stream *source);

/**
 * @brief Replace grain state atomically, then restart phases using the connected RNG.
 * @param self Initialized processor.
 * @param grains Positive count with representable allocation products.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure preserves state and RNG.
 */
asig_status asig_granulator_set_grains(asig_granulator *self, int grains);

/**
 * @brief Restart grain slots and jittered phase offsets while retaining the global phasor.
 * @param self Initialized processor. Consumes one uniform draw per grain when random_state is non-NULL.
 */
void asig_granulator_restart(asig_granulator *self);

/**
 * @brief Change the phase-cycle duration without resetting history.
 * @param self Initialized processor.
 * @param value Finite positive duration in seconds, representable at sample precision.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves duration.
 */
asig_status asig_granulator_set_basedur(asig_granulator *self, double value);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_GRANULATOR_H
