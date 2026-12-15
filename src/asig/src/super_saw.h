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

/** @file super_saw.h
 * @brief SuperSaw numerical processing and persistent state.
 */
#ifndef ASIG_SUPER_SAW_H
#define ASIG_SUPER_SAW_H

#include "object.h"
#include "server.h"
#include "table.h"
#include "interpolation.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Roland JP-8000 Supersaw emulator.
 *
 * This object implements an emulation of the Roland JP-8000 Supersaw algorithm. The shape of the
 * waveform is produced from 7 sawtooth oscillators detuned against each other over a period of time. It
 * allows control over the depth of the detuning and the balance between central and sideband
 * oscillators.
 *
 * Initialize before use, keep storage stable and serialize all access. Borrowed owners outlive connections.
 * Stop/play retains numerical history unless the host explicitly resets it; initialization is unregistered.
 * Mixes seven detuned saw phases and a retained high-pass filter. Detune and balance clip to [0,1];
 * frequency clips to [1,0.49*sample_rate] in sample precision. Phases are double precision and advance
 * with a single wrap. Fixed detune/balance tables preserve the selected sample precision.
 *
 * Owned SuperSaw with borrowed providers.
 */
typedef struct asig_super_saw
{
    asig_object base; /**< Owned output, arithmetic, scheduling and configuration snapshot. */
    void (*process)(struct asig_super_saw *self); /**< Cached generation kernel. */
    double freq; /**< Frequency in Hz; scalar default 100. */
    const asig_stream *freq_stream; /**< Optional borrowed audio control block. */
    double detune; /**< Detuning fraction; scalar default 0.5. */
    const asig_stream *detune_stream; /**< Optional borrowed audio control block. */
    double bal; /**< Oscillator balance fraction; scalar default 0.7. */
    const asig_stream *bal_stream; /**< Optional borrowed audio control block. */
    double pointer_pos[7]; /**< Retained phase in bipolar saw cycles. */
    asig_sample x1; /**< Persistent numerical state or configuration. */
    asig_sample x2; /**< Persistent numerical state or configuration. */
    asig_sample y1; /**< Persistent numerical state or configuration. */
    asig_sample y2; /**< Persistent numerical state or configuration. */
    asig_sample c; /**< Retained filter cosine coefficient. */
    asig_sample w0; /**< Persistent numerical state or configuration. */
    asig_sample alpha; /**< Persistent numerical state or configuration. */
    asig_sample b0; /**< Persistent numerical state or configuration. */
    asig_sample b1; /**< Persistent numerical state or configuration. */
    asig_sample b2; /**< Persistent numerical state or configuration. */
    asig_sample a0; /**< Persistent numerical state or configuration. */
    asig_sample a1; /**< Persistent numerical state or configuration. */
    asig_sample a2; /**< Persistent numerical state or configuration. */
    asig_sample last_filter_freq; /**< Last high-pass coefficient frequency in Hz. */
    asig_sample nyquist; /**< Upper frequency bound in Hz, 0.49*sample_rate. */
} asig_super_saw;

/**
 * @brief Initialize an inactive, unregistered SuperSaw with default controls and initial history.
 * @param self Uninitialized or destroyed stable storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocations must fit size_t.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_super_saw_init(asig_super_saw *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Initialize from effective server configuration without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; subsequent configuration changes do not reconfigure self.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_super_saw_init_from_server(
    asig_super_saw *self,
    const asig_server *server,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation or host calls.
 * @param self Initialized object with live providers; serialize edits and processing. Applies configured arithmetic after generation.
 */
void asig_super_saw_process(asig_super_saw *self);

/**
 * @brief Unregister and release storage; consumers must disconnect first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_super_saw_destroy(asig_super_saw *self);

/**
 * @brief Set frequency in hz as a scalar or per-sample block.
 * @param self Initialized object.
 * @param value Frequency in Hz; used only for NULL source and converted to sample precision by the selected kernel.
 * @param source Optional borrowed stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, source and dispatch.
 */
asig_status asig_super_saw_set_freq(asig_super_saw *self, double value, const asig_stream *source);

/**
 * @brief Set detuning fraction as a scalar or per-sample block.
 * @param self Initialized object.
 * @param value Detuning fraction; used only for NULL source and converted to sample precision by the selected kernel.
 * @param source Optional borrowed stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, source and dispatch.
 */
asig_status asig_super_saw_set_detune(asig_super_saw *self, double value, const asig_stream *source);

/**
 * @brief Set oscillator balance fraction as a scalar or per-sample block.
 * @param self Initialized object.
 * @param value Oscillator balance fraction; used only for NULL source and converted to sample precision by the selected kernel.
 * @param source Optional borrowed stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, source and dispatch.
 */
asig_status asig_super_saw_set_bal(asig_super_saw *self, double value, const asig_stream *source);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_SUPER_SAW_H
