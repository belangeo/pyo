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

/** @file particle2.h
 * @brief Native MainParticle2 state, resource connections and processing.
 */
#ifndef ASIG_PARTICLE2_H
#define ASIG_PARTICLE2_H

#include "multi_output.h"
#include "table.h"
#include "server.h"
#include "random.h"
#include "interpolation.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief An even more full control granular synthesis generator.
 *
 * This granulator object offers all the same controls as the Particle object with additionally an
 * independently controllable filter per grain. The filters use the same implementation as the Biquad
 * object.
 *
 * Keep initialized storage at a stable address. Serialize processing, edits and shared RNG access.
 * Tables include an accessible guard sample. Providers and RNG state must outlive every connection.
 * Resource edits/resizes remain visible; out-of-range active grain reads return zero. Stop/play keeps history.
 *
 * Owned MainParticle2 with borrowed live tables and controls.
 */
typedef struct asig_particle2
{
    asig_multi_output base; /**< Owned scheduling, configuration and output storage. */
    void (*process)(struct asig_particle2 *self); /**< Cached control-rate kernel. */
    const asig_table *table; /**< Borrowed live guarded resource. */
    const asig_table *env; /**< Borrowed live guarded resource. */
    double dens; /**< Scalar dens; initial value 50. */
    const asig_stream *dens_stream; /**< Optional borrowed audio control. */
    double pitch; /**< Scalar pitch; initial value 1. */
    const asig_stream *pitch_stream; /**< Optional borrowed audio control. */
    double pos; /**< Scalar pos; initial value 0.0. */
    const asig_stream *pos_stream; /**< Optional borrowed audio control. */
    double dur; /**< Scalar dur; initial value 0.1. */
    const asig_stream *dur_stream; /**< Optional borrowed audio control. */
    double dev; /**< Scalar dev; initial value 0. */
    const asig_stream *dev_stream; /**< Optional borrowed audio control. */
    double pan; /**< Scalar pan; initial value 0.5. */
    const asig_stream *pan_stream; /**< Optional borrowed audio control. */
    double filterq; /**< Scalar filterq; initial value 0.7. */
    const asig_stream *filterq_stream; /**< Optional borrowed audio control. */
    double filtertype; /**< Scalar filtertype; initial value 0. */
    const asig_stream *filtertype_stream; /**< Optional borrowed audio control. */
    double filterfreq; /**< Scalar filterfreq; initial value sample_rate * 0.49. */
    const asig_stream *filterfreq_stream; /**< Optional borrowed audio control. */
    asig_sample *last_freq; /**< Persistent processing state. */
    asig_sample *last_q; /**< Persistent processing state. */
    asig_sample *last_type; /**< Persistent processing state. */
    asig_sample *x1; /**< Persistent processing state. */
    asig_sample *x2; /**< Persistent processing state. */
    asig_sample *y1; /**< Persistent processing state. */
    asig_sample *y2; /**< Persistent processing state. */
    asig_sample *c; /**< Persistent processing state. */
    asig_sample *w0; /**< Persistent processing state. */
    asig_sample *alpha; /**< Persistent processing state. */
    asig_sample *qcomp; /**< Persistent processing state. */
    asig_sample *b0; /**< Persistent processing state. */
    asig_sample *b1; /**< Persistent processing state. */
    asig_sample *b2; /**< Persistent processing state. */
    asig_sample *a0; /**< Persistent processing state. */
    asig_sample *a1; /**< Persistent processing state. */
    asig_sample *a2; /**< Persistent processing state. */
    asig_sample *gpos; /**< Persistent processing state. */
    asig_sample *glen; /**< Persistent processing state. */
    asig_sample *inc; /**< Persistent processing state. */
    asig_sample *phase; /**< Persistent processing state. */
    asig_sample *amp1; /**< Persistent processing state. */
    asig_sample *amp2; /**< Persistent processing state. */
    int *flags; /**< Persistent processing state. */
    int *k1; /**< Persistent processing state. */
    int *k2; /**< Persistent processing state. */
    int num; /**< Persistent processing state. */
    double timer; /**< Persistent processing state. */
    double dev_factor; /**< Persistent processing state. */
    double sr_scale; /**< Persistent processing state. */
    asig_sample one_on_sr; /**< Persistent processing state. */
    asig_sample nyquist; /**< Persistent processing state. */
    asig_sample twopi_over_sr; /**< Persistent processing state. */
    asig_sample sr_on_rand_max; /**< Persistent processing state. */
    uint32_t *random_state; /**< Borrowed shared RNG state; host serializes all accesses. */
    asig_sample *storage; /**< Owned sample-state allocation. */
    int *integer_storage; /**< Owned grain flags and channel offsets. */
} asig_particle2;

/**
 * @brief Initialize inactive, unregistered MainParticle2 state with default scalar controls.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocation products must fit native limits.
 * @param table Borrowed initialized guarded table, at most INT_MAX / 4 samples; owner must outlive connection.
 * @param env Borrowed initialized guarded table, at most INT_MAX / 4 samples; owner must outlive connection.
 * @param channels Positive fixed output channel count; channels * frames must fit int.
 * @param random_state Borrowed initialized shared state word; owner outlives connections. Must not be NULL.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_particle2_init(
    asig_particle2 *self,
    double sample_rate,
    int frames,
    const asig_table *table,
    const asig_table *env,
    int channels,
    uint32_t *random_state,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registration.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param server Initialized server; later configuration changes do not reconfigure self.
 * @param table Borrowed initialized guarded table, at most INT_MAX / 4 samples; owner must outlive connection.
 * @param env Borrowed initialized guarded table, at most INT_MAX / 4 samples; owner must outlive connection.
 * @param channels Positive fixed output channel count; channels * frames must fit int.
 * @param random_state Borrowed initialized shared state word; owner outlives connections. Must not be NULL.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_particle2_init_from_server(
    asig_particle2 *self,
    const asig_server *server,
    const asig_table *table,
    const asig_table *env,
    int channels,
    uint32_t *random_state,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and free owned state; consumers must disconnect first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_particle2_destroy(asig_particle2 *self);

/**
 * @brief Process one block with live resources and cached dispatch, without allocation.
 * @param self Initialized processor; hosts serialize processing, resource edits and RNG access.
 */
void asig_particle2_process(asig_particle2 *self);

/**
 * @brief Replace a guarded resource without resetting active playback.
 * @param self Initialized processor.
 * @param table Borrowed valid guarded descriptor; its owner must outlive connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_particle2_set_table(asig_particle2 *self, const asig_table *table);

/**
 * @brief Replace a guarded resource without resetting active playback.
 * @param self Initialized processor.
 * @param env Borrowed valid guarded descriptor; its owner must outlive connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_particle2_set_env(asig_particle2 *self, const asig_table *env);

/**
 * @brief Connect a scalar or audio control while retaining playback state.
 * Density drives the start scheduler; other controls latch when a new grain starts.
 * @param self Initialized processor.
 * @param value Grains per second. Used only when source is NULL.
 * @param source Optional readable block of at least base.bufsize samples; provider must outlive connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_particle2_set_dens(asig_particle2 *self, double value, const asig_stream *source);

/**
 * @brief Connect a scalar or audio control while retaining playback state.
 * Density drives the start scheduler; other controls latch when a new grain starts.
 * @param self Initialized processor.
 * @param value Playback ratio. Used only when source is NULL.
 * @param source Optional readable block of at least base.bufsize samples; provider must outlive connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_particle2_set_pitch(asig_particle2 *self, double value, const asig_stream *source);

/**
 * @brief Connect a scalar or audio control while retaining playback state.
 * Density drives the start scheduler; other controls latch when a new grain starts.
 * @param self Initialized processor.
 * @param value Starting position in table samples. Used only when source is NULL.
 * @param source Optional readable block of at least base.bufsize samples; provider must outlive connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_particle2_set_pos(asig_particle2 *self, double value, const asig_stream *source);

/**
 * @brief Connect a scalar or audio control while retaining playback state.
 * Density drives the start scheduler; other controls latch when a new grain starts.
 * @param self Initialized processor.
 * @param value Grain/loop duration in seconds. Used only when source is NULL.
 * @param source Optional readable block of at least base.bufsize samples; provider must outlive connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_particle2_set_dur(asig_particle2 *self, double value, const asig_stream *source);

/**
 * @brief Connect a scalar or audio control while retaining playback state.
 * Density drives the start scheduler; other controls latch when a new grain starts.
 * @param self Initialized processor.
 * @param value Timing deviation fraction. Used only when source is NULL.
 * @param source Optional readable block of at least base.bufsize samples; provider must outlive connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_particle2_set_dev(asig_particle2 *self, double value, const asig_stream *source);

/**
 * @brief Connect a scalar or audio control while retaining playback state.
 * Density drives the start scheduler; other controls latch when a new grain starts.
 * @param self Initialized processor.
 * @param value Normalized channel position. Used only when source is NULL.
 * @param source Optional readable block of at least base.bufsize samples; provider must outlive connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_particle2_set_pan(asig_particle2 *self, double value, const asig_stream *source);

/**
 * @brief Connect a scalar or audio control while retaining playback state.
 * Density drives the start scheduler; other controls latch when a new grain starts.
 * @param self Initialized processor.
 * @param value Grain filter Q. Used only when source is NULL.
 * @param source Optional readable block of at least base.bufsize samples; provider must outlive connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_particle2_set_filterq(asig_particle2 *self, double value, const asig_stream *source);

/**
 * @brief Connect a scalar or audio control while retaining playback state.
 * Density drives the start scheduler; other controls latch when a new grain starts.
 * @param self Initialized processor.
 * @param value Grain filter selector, rounded to 0 through 4. Used only when source is NULL.
 * @param source Optional readable block of at least base.bufsize samples; provider must outlive connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_particle2_set_filtertype(asig_particle2 *self, double value, const asig_stream *source);

/**
 * @brief Connect a scalar or audio control while retaining playback state.
 * Density drives the start scheduler; other controls latch when a new grain starts.
 * @param self Initialized processor.
 * @param value Grain filter frequency in Hz. Used only when source is NULL.
 * @param source Optional readable block of at least base.bufsize samples; provider must outlive connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_particle2_set_filterfreq(asig_particle2 *self, double value, const asig_stream *source);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_PARTICLE2_H
