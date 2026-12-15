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

/** @file pulsar.h
 * @brief Pulsar numerical processing and persistent state.
 */
#ifndef ASIG_PULSAR_H
#define ASIG_PULSAR_H

#include "object.h"
#include "server.h"
#include "table.h"
#include "interpolation.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Pulsar synthesis oscillator.
 *
 * Pulsar synthesis produces a train of sound particles called pulsars that can make rhythms or tones,
 * depending on the fundamental frequency of the train. Varying the `frac` parameter changes the portion
 * of the period assigned to the waveform and the portion of the period assigned to its following
 * silence, but maintain the overall pulsar period. This results in an effect much like a sweeping
 * band-pass filter.
 *
 * Initialize before use, keep storage stable and serialize all access. Borrowed owners outlive connections.
 * Stop/play retains numerical history unless the host explicitly resets it; initialization is unregistered.
 * The sample-precision phase advances before lookup. The clipped duty fraction selects the active
 * portion of each cycle. Waveform interpolation is selectable; the envelope uses linear interpolation.
 * A zero duty cycle normally emits silence. Both borrowed tables include a guard sample.
 *
 * Owned Pulsar with borrowed providers.
 */
typedef struct asig_pulsar
{
    asig_object base; /**< Owned output, arithmetic, scheduling and configuration snapshot. */
    void (*process)(struct asig_pulsar *self); /**< Cached generation kernel. */
    const asig_table *table; /**< Borrowed guarded table descriptor; owner outlives connection. */
    const asig_table *env; /**< Borrowed guarded table descriptor; owner outlives connection. */
    double freq; /**< Frequency in Hz; scalar default 100. */
    const asig_stream *freq_stream; /**< Optional borrowed audio control block. */
    double phase; /**< Phase offset in cycles; scalar default 0. */
    const asig_stream *phase_stream; /**< Optional borrowed audio control block. */
    double frac; /**< Pulse duty fraction; scalar default 0.5. */
    const asig_stream *frac_stream; /**< Optional borrowed audio control block. */
    asig_sample pointer_pos; /**< Retained phase in cycles. */
    int interp; /**< Interpolation mode, one through four after normalization. */
    asig_interpolation_fn interp_func_ptr; /**< Cached table interpolation kernel. */
} asig_pulsar;

/**
 * @brief Initialize an inactive, unregistered Pulsar with default controls and initial history.
 * @param self Uninitialized or destroyed stable storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocations must fit size_t.
 * @param table Borrowed nonempty guarded table with stable descriptor; owner outlives connection.
 * @param env Borrowed nonempty guarded table with stable descriptor; owner outlives connection.
 * @param interp Interpolation mode: 0 or 2 linear, 1 none, 3 cosine, 4 cubic. Other values fail.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_pulsar_init(
    asig_pulsar *self,
    double sample_rate,
    int frames,
    const asig_table *table,
    const asig_table *env,
    int interp,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from effective server configuration without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; subsequent configuration changes do not reconfigure self.
 * @param table Borrowed nonempty guarded table with stable descriptor; owner outlives connection.
 * @param env Borrowed nonempty guarded table with stable descriptor; owner outlives connection.
 * @param interp Interpolation mode: 0 or 2 linear, 1 none, 3 cosine, 4 cubic. Other values fail.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_pulsar_init_from_server(
    asig_pulsar *self,
    const asig_server *server,
    const asig_table *table,
    const asig_table *env,
    int interp,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation or host calls.
 * @param self Initialized object with live providers; serialize edits and processing. Applies configured arithmetic after generation.
 */
void asig_pulsar_process(asig_pulsar *self);

/**
 * @brief Unregister and release storage; consumers must disconnect first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_pulsar_destroy(asig_pulsar *self);

/**
 * @brief Replace the borrowed table descriptor without resetting numerical history.
 * @param self Initialized object.
 * @param table Nonempty guarded table; owner outlives connection. Live edits/replacement are serialized with processing.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves connection.
 */
asig_status asig_pulsar_set_table(asig_pulsar *self, const asig_table *table);

/**
 * @brief Replace the borrowed env descriptor without resetting numerical history.
 * @param self Initialized object.
 * @param env Nonempty guarded table; owner outlives connection. Live edits/replacement are serialized with processing.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves connection.
 */
asig_status asig_pulsar_set_env(asig_pulsar *self, const asig_table *env);

/**
 * @brief Set frequency in hz as a scalar or per-sample block.
 * @param self Initialized object.
 * @param value Frequency in Hz; used only for NULL source and converted to sample precision by the selected kernel.
 * @param source Optional borrowed stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, source and dispatch.
 */
asig_status asig_pulsar_set_freq(asig_pulsar *self, double value, const asig_stream *source);

/**
 * @brief Set phase offset in cycles as a scalar or per-sample block.
 * @param self Initialized object.
 * @param value Phase offset in cycles; used only for NULL source and converted to sample precision by the selected kernel.
 * @param source Optional borrowed stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, source and dispatch.
 */
asig_status asig_pulsar_set_phase(asig_pulsar *self, double value, const asig_stream *source);

/**
 * @brief Set pulse duty fraction as a scalar or per-sample block.
 * @param self Initialized object.
 * @param value Pulse duty fraction; used only for NULL source and converted to sample precision by the selected kernel.
 * @param source Optional borrowed stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, source and dispatch.
 */
asig_status asig_pulsar_set_frac(asig_pulsar *self, double value, const asig_stream *source);

/**
 * @brief Change interp without resetting numerical history.
 * @param self Initialized object.
 * @param value Interpolation mode: 0 or 2 linear, 1 none, 3 cosine, 4 cubic. Other values fail.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves settings and dispatch.
 */
asig_status asig_pulsar_set_interp(asig_pulsar *self, int value);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_PULSAR_H
