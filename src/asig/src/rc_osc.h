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

/** @file rc_osc.h
 * @brief RCOsc numerical processing and persistent state.
 */
#ifndef ASIG_RC_OSC_H
#define ASIG_RC_OSC_H

#include "object.h"
#include "server.h"
#include "table.h"
#include "interpolation.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Waveform aproximation of a RC circuit.
 *
 * A RC circuit is a capacitor and a resistor in series, giving a logarithmic growth followed by an
 * exponential decay.
 *
 * Initialize before use, keep storage stable and serialize all access. Borrowed owners outlive connections.
 * Stop/play retains numerical history unless the host explicitly resets it; initialization is unregistered.
 * Uses sample-precision phase and clipped sharpness to generate an RC waveform. Frequency is in Hz;
 * sharpness is dimensionless. Reset clears phase without changing output, controls or scheduling.
 *
 * Owned RCOsc with borrowed providers.
 */
typedef struct asig_rc_osc
{
    asig_object base; /**< Owned output, arithmetic, scheduling and configuration snapshot. */
    void (*process)(struct asig_rc_osc *self); /**< Cached generation kernel. */
    double freq; /**< Frequency in Hz; scalar default 100. */
    const asig_stream *freq_stream; /**< Optional borrowed audio control block. */
    double sharp; /**< Sharpness fraction; scalar default 0.25. */
    const asig_stream *sharp_stream; /**< Optional borrowed audio control block. */
    asig_sample pointer_pos; /**< Retained phase in cycles. */
} asig_rc_osc;

/**
 * @brief Initialize an inactive, unregistered RCOsc with default controls and initial history.
 * @param self Uninitialized or destroyed stable storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocations must fit size_t.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_rc_osc_init(asig_rc_osc *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Initialize from effective server configuration without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; subsequent configuration changes do not reconfigure self.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_rc_osc_init_from_server(asig_rc_osc *self, const asig_server *server, const asig_allocator *allocator);

/**
 * @brief Render one block without allocation or host calls.
 * @param self Initialized object with live providers; serialize edits and processing. Applies configured arithmetic after generation.
 */
void asig_rc_osc_process(asig_rc_osc *self);

/**
 * @brief Unregister and release storage; consumers must disconnect first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_rc_osc_destroy(asig_rc_osc *self);

/**
 * @brief Set frequency in hz as a scalar or per-sample block.
 * @param self Initialized object.
 * @param value Frequency in Hz; used only for NULL source and converted to sample precision by the selected kernel.
 * @param source Optional borrowed stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, source and dispatch.
 */
asig_status asig_rc_osc_set_freq(asig_rc_osc *self, double value, const asig_stream *source);

/**
 * @brief Set sharpness fraction as a scalar or per-sample block.
 * @param self Initialized object.
 * @param value Sharpness fraction; used only for NULL source and converted to sample precision by the selected kernel.
 * @param source Optional borrowed stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, source and dispatch.
 */
asig_status asig_rc_osc_set_sharp(asig_rc_osc *self, double value, const asig_stream *source);

/**
 * @brief Reset the oscillator position; other history and scheduling remain unchanged.
 * @param self Initialized object.
 */
void asig_rc_osc_reset(asig_rc_osc *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_RC_OSC_H
