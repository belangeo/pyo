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

/** @file cross_fm.h
 * @brief CrossFm numerical processing and persistent state.
 */
#ifndef ASIG_CROSS_FM_H
#define ASIG_CROSS_FM_H

#include "object.h"
#include "server.h"
#include "table.h"
#include "interpolation.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Cross frequency modulation generator.
 *
 * Frequency modulation synthesis where the output of both oscillators modulates the frequency of the
 * other one.
 *
 * Initialize before use, keep storage stable and serialize all access. Borrowed owners outlive connections.
 * Stop/play retains numerical history unless the host explicitly resets it; initialization is unregistered.
 * Cross-modulates two sine cycles with separate modulation indices and a retained carrier sample.
 * Four control blocks use workspace allocated during initialization.
 *
 * Owned CrossFm with borrowed providers.
 */
typedef struct asig_cross_fm
{
    asig_sample *scratch; /**< Owned four-block control workspace, allocated at initialization. */
    asig_object base; /**< Owned output, arithmetic, scheduling and configuration snapshot. */
    void (*process)(struct asig_cross_fm *self); /**< Cached generation kernel. */
    double car; /**< Carrier frequency in Hz; scalar default 100. */
    const asig_stream *car_stream; /**< Optional borrowed audio control block. */
    double ratio; /**< Modulator/carrier frequency ratio; scalar default 0.5. */
    const asig_stream *ratio_stream; /**< Optional borrowed audio control block. */
    double ind1; /**< First modulation index; scalar default 2. */
    const asig_stream *ind1_stream; /**< Optional borrowed audio control block. */
    double ind2; /**< Second modulation index; scalar default 2. */
    const asig_stream *ind2_stream; /**< Optional borrowed audio control block. */
    asig_sample pointer_pos_car; /**< Persistent numerical state or configuration. */
    asig_sample pointer_pos_mod; /**< Persistent numerical state or configuration. */
    asig_sample scale_factor; /**< Table-sample increment per Hz. */
    asig_sample car_val; /**< Persistent numerical state or configuration. */
} asig_cross_fm;

/**
 * @brief Initialize an inactive, unregistered CrossFm with default controls and initial history.
 * @param self Uninitialized or destroyed stable storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocations must fit size_t.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_cross_fm_init(asig_cross_fm *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Initialize from effective server configuration without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; subsequent configuration changes do not reconfigure self.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_cross_fm_init_from_server(
    asig_cross_fm *self,
    const asig_server *server,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation or host calls.
 * @param self Initialized object with live providers; serialize edits and processing. Applies configured arithmetic after generation.
 */
void asig_cross_fm_process(asig_cross_fm *self);

/**
 * @brief Unregister and release storage; consumers must disconnect first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_cross_fm_destroy(asig_cross_fm *self);

/**
 * @brief Set carrier frequency in hz as a scalar or per-sample block.
 * @param self Initialized object.
 * @param value Carrier frequency in Hz; used only for NULL source and converted to sample precision by the selected kernel.
 * @param source Optional borrowed stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, source and dispatch.
 */
asig_status asig_cross_fm_set_car(asig_cross_fm *self, double value, const asig_stream *source);

/**
 * @brief Set modulator/carrier frequency ratio as a scalar or per-sample block.
 * @param self Initialized object.
 * @param value Modulator/carrier frequency ratio; used only for NULL source and converted to sample precision by the selected kernel.
 * @param source Optional borrowed stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, source and dispatch.
 */
asig_status asig_cross_fm_set_ratio(asig_cross_fm *self, double value, const asig_stream *source);

/**
 * @brief Set first modulation index as a scalar or per-sample block.
 * @param self Initialized object.
 * @param value First modulation index; used only for NULL source and converted to sample precision by the selected kernel.
 * @param source Optional borrowed stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, source and dispatch.
 */
asig_status asig_cross_fm_set_ind1(asig_cross_fm *self, double value, const asig_stream *source);

/**
 * @brief Set second modulation index as a scalar or per-sample block.
 * @param self Initialized object.
 * @param value Second modulation index; used only for NULL source and converted to sample precision by the selected kernel.
 * @param source Optional borrowed stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, source and dispatch.
 */
asig_status asig_cross_fm_set_ind2(asig_cross_fm *self, double value, const asig_stream *source);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_CROSS_FM_H
