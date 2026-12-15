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

/** @file phasor.h
 * @brief Phasor numerical processing and persistent state.
 */
#ifndef ASIG_PHASOR_H
#define ASIG_PHASOR_H

#include "object.h"
#include "server.h"
#include "table.h"
#include "interpolation.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief A simple phase incrementor.
 *
 * Output is a periodic ramp from 0 to 1.
 *
 * Initialize before use, keep storage stable and serialize all access. Borrowed owners outlive connections.
 * Stop/play retains numerical history unless the host explicitly resets it; initialization is unregistered.
 * Emits phase before advancing its double-precision position. Phase offset clips to [0,1].
 * Position and output perform one wrap per sample, preserving behavior beyond the normal frequency range.
 *
 * Owned Phasor with borrowed providers.
 */
typedef struct asig_phasor
{
    asig_object base; /**< Owned output, arithmetic, scheduling and configuration snapshot. */
    void (*process)(struct asig_phasor *self); /**< Cached generation kernel. */
    double freq; /**< Frequency in Hz; scalar default 100. */
    const asig_stream *freq_stream; /**< Optional borrowed audio control block. */
    double phase; /**< Phase offset in cycles; scalar default 0. */
    const asig_stream *phase_stream; /**< Optional borrowed audio control block. */
    double pointer_pos; /**< Retained phase in cycles. */
} asig_phasor;

/**
 * @brief Initialize an inactive, unregistered Phasor with default controls and initial history.
 * @param self Uninitialized or destroyed stable storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocations must fit size_t.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_phasor_init(asig_phasor *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Initialize from effective server configuration without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; subsequent configuration changes do not reconfigure self.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_phasor_init_from_server(asig_phasor *self, const asig_server *server, const asig_allocator *allocator);

/**
 * @brief Render one block without allocation or host calls.
 * @param self Initialized object with live providers; serialize edits and processing. Applies configured arithmetic after generation.
 */
void asig_phasor_process(asig_phasor *self);

/**
 * @brief Unregister and release storage; consumers must disconnect first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_phasor_destroy(asig_phasor *self);

/**
 * @brief Set frequency in hz as a scalar or per-sample block.
 * @param self Initialized object.
 * @param value Frequency in Hz; used only for NULL source and converted to sample precision by the selected kernel.
 * @param source Optional borrowed stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, source and dispatch.
 */
asig_status asig_phasor_set_freq(asig_phasor *self, double value, const asig_stream *source);

/**
 * @brief Set phase offset in cycles as a scalar or per-sample block.
 * @param self Initialized object.
 * @param value Phase offset in cycles; used only for NULL source and converted to sample precision by the selected kernel.
 * @param source Optional borrowed stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, source and dispatch.
 */
asig_status asig_phasor_set_phase(asig_phasor *self, double value, const asig_stream *source);

/**
 * @brief Reset the oscillator position; other history and scheduling remain unchanged.
 * @param self Initialized object.
 */
void asig_phasor_reset(asig_phasor *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_PHASOR_H
