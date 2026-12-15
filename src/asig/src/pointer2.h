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

/** @file pointer2.h
 * @brief Pointer2 numerical processing and persistent state.
 */
#ifndef ASIG_POINTER2_H
#define ASIG_POINTER2_H

#include "object.h"
#include "server.h"
#include "table.h"
#include "interpolation.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief High quality table reader with control on the pointer position.
 *
 * Initialize before use, keep storage stable and serialize all access. Borrowed owners outlive connections.
 * Stop/play retains numerical history unless the host explicitly resets it; initialization is unregistered.
 * Reads an audio-rate index in cycles with selectable interpolation. Nonzero autosmooth enables
 * two adaptive low-pass stages when the table-position step is less than one sample. The coefficient
 * uses the live table sampling rate; table replacement and smoothing changes retain filter history.
 *
 * Owned Pointer2 with borrowed providers.
 */
typedef struct asig_pointer2
{
    asig_object base; /**< Owned output, arithmetic, scheduling and configuration snapshot. */
    void (*process)(struct asig_pointer2 *self); /**< Cached generation kernel. */
    const asig_table *table; /**< Borrowed guarded table descriptor; owner outlives connection. */
    const asig_stream *index_stream; /**< Borrowed required audio block; owner outlives connection. */
    int interp; /**< Interpolation mode, one through four after normalization. */
    int autosmooth; /**< Nonzero enables adaptive smoothing. */
    asig_sample y1; /**< Persistent numerical state or configuration. */
    asig_sample y2; /**< Persistent numerical state or configuration. */
    asig_sample last_ph; /**< Last table position in samples for smoothing. */
    asig_sample m_two_pi_over_sr; /**< Negative 2*pi/sample_rate in radians per Hz. */
    asig_interpolation_fn interp_func_ptr; /**< Cached table interpolation kernel. */
} asig_pointer2;

/**
 * @brief Initialize an inactive, unregistered Pointer2 with default controls and initial history.
 * @param self Uninitialized or destroyed stable storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocations must fit size_t.
 * @param table Borrowed nonempty guarded table with stable descriptor; owner outlives connection.
 * @param index_stream Borrowed readable block of at least frames samples; owner outlives connection.
 * @param interp Interpolation mode: 0 or 2 linear, 1 none, 3 cosine, 4 cubic. Other values fail.
 * @param autosmooth Zero disables smoothing; nonzero enables the two-stage adaptive low-pass.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_pointer2_init(
    asig_pointer2 *self,
    double sample_rate,
    int frames,
    const asig_table *table,
    const asig_stream *index_stream,
    int interp,
    int autosmooth,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from effective server configuration without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; subsequent configuration changes do not reconfigure self.
 * @param table Borrowed nonempty guarded table with stable descriptor; owner outlives connection.
 * @param index_stream Borrowed readable block of at least frames samples; owner outlives connection.
 * @param interp Interpolation mode: 0 or 2 linear, 1 none, 3 cosine, 4 cubic. Other values fail.
 * @param autosmooth Zero disables smoothing; nonzero enables the two-stage adaptive low-pass.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_pointer2_init_from_server(
    asig_pointer2 *self,
    const asig_server *server,
    const asig_table *table,
    const asig_stream *index_stream,
    int interp,
    int autosmooth,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation or host calls.
 * @param self Initialized object with live providers; serialize edits and processing. Applies configured arithmetic after generation.
 */
void asig_pointer2_process(asig_pointer2 *self);

/**
 * @brief Unregister and release storage; consumers must disconnect first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_pointer2_destroy(asig_pointer2 *self);

/**
 * @brief Replace the borrowed table descriptor without resetting numerical history.
 * @param self Initialized object.
 * @param table Nonempty guarded table; owner outlives connection. Live edits/replacement are serialized with processing.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves connection.
 */
asig_status asig_pointer2_set_table(asig_pointer2 *self, const asig_table *table);

/**
 * @brief Replace the required borrowed index block without resetting history.
 * @param self Initialized object.
 * @param source Readable stream with at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves connection.
 */
asig_status asig_pointer2_set_index(asig_pointer2 *self, const asig_stream *source);

/**
 * @brief Change interp without resetting numerical history.
 * @param self Initialized object.
 * @param value Interpolation mode: 0 or 2 linear, 1 none, 3 cosine, 4 cubic. Other values fail.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves settings and dispatch.
 */
asig_status asig_pointer2_set_interp(asig_pointer2 *self, int value);

/**
 * @brief Change autosmooth without resetting numerical history.
 * @param self Initialized object.
 * @param value Zero disables smoothing; nonzero enables the two-stage adaptive low-pass.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves settings and dispatch.
 */
asig_status asig_pointer2_set_autosmooth(asig_pointer2 *self, int value);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_POINTER2_H
