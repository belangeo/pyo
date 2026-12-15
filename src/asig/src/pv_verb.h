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

/** @file pv_verb.h
 * @brief Native phase-vocoder processing and frame storage.
 */
#ifndef ASIG_PV_VERB_H
#define ASIG_PV_VERB_H

#include "pv_object.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Spectral domain reverberation.
 *
 * Owned spectral reverb with borrowed input and optional audio controls; do not move while connected.
 */
typedef struct asig_pv_verb
{
    asig_pv_object base; /**< Owned scheduled output. */
    const asig_pv_stream *input; /**< Borrowed compatible spectral source. */
    asig_sample revtime; /**< Dimensionless scalar reverberation control, clipped during processing. */
    asig_sample damp; /**< Dimensionless scalar damping control, clipped during processing. */
    const asig_stream *revtime_stream; /**< Optional borrowed audio reverberation control sampled at hop boundaries. */
    const asig_stream *damp_stream; /**< Optional borrowed audio damping control sampled at hop boundaries. */
    asig_sample *history; /**< Owned magnitude/frequency history. */
    asig_sample *l_magn; /**< Borrowed stored per-bin magnitude history. */
    asig_sample *l_freq; /**< Borrowed stored per-bin frequency history, in Hz. */
    int overcount; /**< Next overlap row. */
    void (*process_kernel)(struct asig_pv_verb *self); /**< Cached scalar/audio dispatch. */
} asig_pv_verb;

/**
 * @brief Initialize inactive spectral reverb without registering its stream.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive effective sample rate in Hz.
 * @param frames Positive fixed block length.
 * @param input Borrowed live PV descriptor with matching configuration; owner must outlive connection.
 * @param allocator Copied callbacks, or NULL for standard allocation; may point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure preserves owned storage.
 */
asig_status asig_pv_verb_init(
    asig_pv_verb *self,
    double sample_rate,
    int frames,
    const asig_pv_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Initialize using the effective server configuration.
 * @param self Uninitialized or destroyed storage.
 * @param server Initialized server; no ownership is taken.
 * @param input Borrowed compatible PV descriptor, kept alive while connected.
 * @param allocator Copied callbacks, or NULL for standard allocation.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure preserves owned storage.
 */
asig_status asig_pv_verb_init_from_server(
    asig_pv_verb *self,
    const asig_server *server,
    const asig_pv_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Prepare source storage before processing; matching dimensions preserve history, changed dimensions reset it.
 * @param self Initialized reverb; serialize preparation and rendering.
 * @param input Borrowed compatible live PV descriptor; failure preserves the connection and owned buffers.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure preserves owned storage.
 */
asig_status asig_pv_verb_prepare_input(asig_pv_verb *self, const asig_pv_stream *input);

/**
 * @brief Select a scalar or audio-rate revtime control without allocating.
 * @param self Initialized reverb.
 * @param value Dimensionless scalar, clipped to [0,1] during processing; not a duration in seconds.
 * @param source Borrowed readable audio control matching base.bufsize, or NULL for scalar mode. Keep owner alive.
 */
void asig_pv_verb_set_revtime(asig_pv_verb *self, double value, const asig_stream *source);

/**
 * @brief Select a scalar or audio-rate damp control without allocating.
 * @param self Initialized reverb.
 * @param value Dimensionless scalar, clipped to [0,1] during processing; not a duration in seconds.
 * @param source Borrowed readable audio control matching base.bufsize, or NULL for scalar mode. Keep owner alive.
 */
void asig_pv_verb_set_damp(asig_pv_verb *self, double value, const asig_stream *source);

/**
 * @brief Process a prepared block without allocating or mutating its input.
 * @param self Initialized prepared reverb; invalid input suppresses the output block.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves owned workspace allocated.
 */
asig_status asig_pv_verb_process(asig_pv_verb *self);

/**
 * @brief Unregister and release owned frame/history storage after consumers disconnect.
 * @param self Initialized, zeroed or destroyed object; NULL is accepted.
 */
void asig_pv_verb_destroy(asig_pv_verb *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_PV_VERB_H
