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

/** @file osc_loop.h
 * @brief OscLoop numerical processing and persistent state.
 */
#ifndef ASIG_OSC_LOOP_H
#define ASIG_OSC_LOOP_H

#include "object.h"
#include "server.h"
#include "table.h"
#include "interpolation.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief A simple oscillator with feedback reading a waveform table.
 *
 * OscLoop reads a waveform table with linear interpolation and feedback control. The oscillator output,
 * multiplied by `feedback`, is added to the position increment and can be used to control the brightness
 * of the oscillator.
 *
 * Initialize before use, keep storage stable and serialize all access. Borrowed owners outlive connections.
 * Stop/play retains numerical history unless the host explicitly resets it; initialization is unregistered.
 * The double-precision position advances before lookup. Feedback clips to [0,1]; interpolation is
 * linear. Table replacement retains position and feedback history. Invalid phases wrap safely to zero.
 *
 * Owned OscLoop with borrowed providers.
 */
typedef struct asig_osc_loop
{
    asig_object base; /**< Owned output, arithmetic, scheduling and configuration snapshot. */
    void (*process)(struct asig_osc_loop *self); /**< Cached generation kernel. */
    const asig_table *table; /**< Borrowed guarded table descriptor; owner outlives connection. */
    double freq; /**< Frequency in Hz; scalar default 1000. */
    const asig_stream *freq_stream; /**< Optional borrowed audio control block. */
    double feedback; /**< Feedback fraction; scalar default 0. */
    const asig_stream *feedback_stream; /**< Optional borrowed audio control block. */
    double pointer_pos; /**< Retained phase in table samples. */
    asig_sample last_value; /**< Previous feedback output sample. */
} asig_osc_loop;

/**
 * @brief Initialize an inactive, unregistered OscLoop with default controls and initial history.
 * @param self Uninitialized or destroyed stable storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocations must fit size_t.
 * @param table Borrowed nonempty guarded table with stable descriptor; owner outlives connection.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_osc_loop_init(
    asig_osc_loop *self,
    double sample_rate,
    int frames,
    const asig_table *table,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from effective server configuration without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; subsequent configuration changes do not reconfigure self.
 * @param table Borrowed nonempty guarded table with stable descriptor; owner outlives connection.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_osc_loop_init_from_server(
    asig_osc_loop *self,
    const asig_server *server,
    const asig_table *table,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation or host calls.
 * @param self Initialized object with live providers; serialize edits and processing. Applies configured arithmetic after generation.
 */
void asig_osc_loop_process(asig_osc_loop *self);

/**
 * @brief Unregister and release storage; consumers must disconnect first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_osc_loop_destroy(asig_osc_loop *self);

/**
 * @brief Replace the borrowed table descriptor without resetting numerical history.
 * @param self Initialized object.
 * @param table Nonempty guarded table; owner outlives connection. Live edits/replacement are serialized with processing.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves connection.
 */
asig_status asig_osc_loop_set_table(asig_osc_loop *self, const asig_table *table);

/**
 * @brief Set frequency in hz as a scalar or per-sample block.
 * @param self Initialized object.
 * @param value Frequency in Hz; used only for NULL source and converted to sample precision by the selected kernel.
 * @param source Optional borrowed stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, source and dispatch.
 */
asig_status asig_osc_loop_set_freq(asig_osc_loop *self, double value, const asig_stream *source);

/**
 * @brief Set feedback fraction as a scalar or per-sample block.
 * @param self Initialized object.
 * @param value Feedback fraction; used only for NULL source and converted to sample precision by the selected kernel.
 * @param source Optional borrowed stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, source and dispatch.
 */
asig_status asig_osc_loop_set_feedback(asig_osc_loop *self, double value, const asig_stream *source);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_OSC_LOOP_H
