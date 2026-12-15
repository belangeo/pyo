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

/** @file table_scale.h
 * @brief TableScale numerical processing and persistent state.
 */
#ifndef ASIG_TABLE_SCALE_H
#define ASIG_TABLE_SCALE_H

#include "object.h"
#include "server.h"
#include "table.h"
#include "interpolation.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Scales all the values contained in a table.
 *
 * TableScale scales the values of `table` argument according to `mul` and `add` arguments and writes the
 * new values in `outtable`.
 *
 * Initialize before use, keep storage stable and serialize all access. Borrowed owners outlive connections.
 * Stop/play retains numerical history unless the host explicitly resets it; initialization is unregistered.
 * Writes the forward overlapping prefix of input and output tables; their guard samples remain
 * unchanged. Scalar arithmetic covers the whole shared logical prefix. When an arithmetic stream is
 * connected, writes stop at base.bufsize to keep control reads bounded; the tail remains unchanged.
 * Main output stays zero. Reverse audio arithmetic uses the same clamping as asig_object.
 *
 * Owned TableScale with borrowed providers.
 */
typedef struct asig_table_scale
{
    asig_object base; /**< Owned output, arithmetic, scheduling and configuration snapshot. */
    void (*process)(struct asig_table_scale *self); /**< Cached generation kernel. */
    const asig_table *table; /**< Borrowed guarded table descriptor; owner outlives connection. */
    asig_table *outtable; /**< Borrowed guarded table descriptor; owner outlives connection. */
} asig_table_scale;

/**
 * @brief Initialize an inactive, unregistered TableScale with default controls and initial history.
 * @param self Uninitialized or destroyed stable storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocations must fit size_t.
 * @param table Borrowed nonempty guarded table with stable descriptor; owner outlives connection.
 * @param outtable Borrowed nonempty guarded table with stable descriptor; owner outlives connection.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_table_scale_init(
    asig_table_scale *self,
    double sample_rate,
    int frames,
    const asig_table *table,
    asig_table *outtable,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from effective server configuration without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; subsequent configuration changes do not reconfigure self.
 * @param table Borrowed nonempty guarded table with stable descriptor; owner outlives connection.
 * @param outtable Borrowed nonempty guarded table with stable descriptor; owner outlives connection.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_table_scale_init_from_server(
    asig_table_scale *self,
    const asig_server *server,
    const asig_table *table,
    asig_table *outtable,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation or host calls.
 * @param self Initialized object with live providers; serialize edits and processing. Edits the connected table without changing its guard sample.
 */
void asig_table_scale_process(asig_table_scale *self);

/**
 * @brief Unregister and release storage; consumers must disconnect first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_table_scale_destroy(asig_table_scale *self);

/**
 * @brief Replace the borrowed table descriptor without resetting numerical history.
 * @param self Initialized object.
 * @param table Nonempty guarded table; owner outlives connection. Live edits/replacement are serialized with processing.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves connection.
 */
asig_status asig_table_scale_set_table(asig_table_scale *self, const asig_table *table);

/**
 * @brief Replace the borrowed outtable descriptor without resetting numerical history.
 * @param self Initialized object.
 * @param outtable Nonempty guarded table; owner outlives connection. Live edits/replacement are serialized with processing.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves connection.
 */
asig_status asig_table_scale_set_outtable(asig_table_scale *self, asig_table *outtable);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_TABLE_SCALE_H
