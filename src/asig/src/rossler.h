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

/** @file rossler.h
 * @brief Rossler numerical processing and persistent state.
 */
#ifndef ASIG_ROSSLER_H
#define ASIG_ROSSLER_H

#include "object.h"
#include "server.h"
#include "table.h"
#include "interpolation.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Chaotic attractor for the Rossler system.
 *
 * The Rossler attractor is a system of three non-linear ordinary differential equations. These
 * differential equations define a continuous-time dynamical system that exhibits chaotic dynamics
 * associated with the fractal properties of the attractor.
 *
 * Initialize before use, keep storage stable and serialize all access. Borrowed owners outlive connections.
 * Stop/play retains numerical history unless the host explicitly resets it; initialization is unregistered.
 * Integrates a three-state Rossler system. Pitch and chaos use the original normalized controls
 * and sample-precision coefficients. Main and alternate raw outputs have independent normalization;
 * arithmetic affects only main output. Some settings can diverge to nonfinite output.
 *
 * Owned Rossler with borrowed providers.
 */
typedef struct asig_rossler
{
    asig_object base; /**< Owned output, arithmetic, scheduling and configuration snapshot. */
    void (*process)(struct asig_rossler *self); /**< Cached generation kernel. */
    double pitch; /**< Normalized chaotic-system pitch; scalar default 0.25. */
    const asig_stream *pitch_stream; /**< Optional borrowed audio control block. */
    double chaos; /**< Normalized chaotic-system chaos; scalar default 0.5. */
    const asig_stream *chaos_stream; /**< Optional borrowed audio control block. */
    asig_sample *alt_buffer; /**< Persistent owned raw output storage. */
    asig_sample v_dx; /**< Persistent numerical state or configuration. */
    asig_sample v_dy; /**< Persistent numerical state or configuration. */
    asig_sample v_dz; /**< Persistent numerical state or configuration. */
    asig_sample v_x; /**< Persistent numerical state or configuration. */
    asig_sample v_y; /**< Persistent numerical state or configuration. */
    asig_sample v_z; /**< Persistent numerical state or configuration. */
    asig_sample p_a; /**< Persistent numerical state or configuration. */
    asig_sample p_b; /**< Persistent numerical state or configuration. */
    asig_sample scale_pitch; /**< Pitch integration rate scale. */
    asig_stream alt_stream; /**< Stable descriptor of the alternate block before output arithmetic. */
} asig_rossler;

/**
 * @brief Initialize an inactive, unregistered Rossler with default controls and initial history.
 * @param self Uninitialized or destroyed stable storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocations must fit size_t.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_rossler_init(asig_rossler *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Initialize from effective server configuration without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; subsequent configuration changes do not reconfigure self.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_rossler_init_from_server(
    asig_rossler *self,
    const asig_server *server,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation or host calls.
 * @param self Initialized object with live providers; serialize edits and processing. Applies configured arithmetic after generation.
 */
void asig_rossler_process(asig_rossler *self);

/**
 * @brief Unregister and release storage; consumers must disconnect first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_rossler_destroy(asig_rossler *self);

/**
 * @brief Set normalized chaotic-system pitch as a scalar or per-sample block.
 * @param self Initialized object.
 * @param value Normalized chaotic-system pitch; used only for NULL source and converted to sample precision by the selected kernel.
 * @param source Optional borrowed stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, source and dispatch.
 */
asig_status asig_rossler_set_pitch(asig_rossler *self, double value, const asig_stream *source);

/**
 * @brief Set normalized chaotic-system chaos as a scalar or per-sample block.
 * @param self Initialized object.
 * @param value Normalized chaotic-system chaos; used only for NULL source and converted to sample precision by the selected kernel.
 * @param source Optional borrowed stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, source and dispatch.
 */
asig_status asig_rossler_set_chaos(asig_rossler *self, double value, const asig_stream *source);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_ROSSLER_H
