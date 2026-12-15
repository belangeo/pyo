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

/** @file table_fill.h
 * @brief TableFill numerical processing and persistent state.
 */
#ifndef ASIG_TABLE_FILL_H
#define ASIG_TABLE_FILL_H

#include "object.h"
#include "server.h"
#include "table.h"
#include "interpolation.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Continuously fills a table with incoming samples.
 *
 * See asig_data_table or asig_new_table to create an empty table.
 *
 * TableFill takes an audio input and writes values into a table, samples by samples. It wraps around the
 * table length when reaching the end of the table.
 *
 * Call asig_table_fill_reset() before starting a new recording to reset the writing position to zero.
 *
 * Initialize before use, keep storage stable and serialize all access. Borrowed owners outlive connections.
 * Stop/play retains numerical history unless the host explicitly resets it; initialization is unregistered.
 * Continuously records the input block into a wrapping table position, without updating its guard.
 * Main output stays zero. Call reset before a new play to restart recording at zero; ordinary stop
 * retains position. A position beyond a resized table is normalized before the next write.
 *
 * Owned TableFill with borrowed providers.
 */
typedef struct asig_table_fill
{
    asig_object base; /**< Owned output, arithmetic, scheduling and configuration snapshot. */
    void (*process)(struct asig_table_fill *self); /**< Cached generation kernel. */
    asig_table *table; /**< Borrowed guarded table descriptor; owner outlives connection. */
    const asig_stream *input_stream; /**< Borrowed required audio block; owner outlives connection. */
    ptrdiff_t pointer; /**< Next recording sample offset. */
} asig_table_fill;

/**
 * @brief Initialize an inactive, unregistered TableFill with default controls and initial history.
 * @param self Uninitialized or destroyed stable storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocations must fit size_t.
 * @param table Borrowed nonempty guarded table with stable descriptor; owner outlives connection.
 * @param input_stream Borrowed readable block of at least frames samples; owner outlives connection.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_table_fill_init(
    asig_table_fill *self,
    double sample_rate,
    int frames,
    asig_table *table,
    const asig_stream *input_stream,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from effective server configuration without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; subsequent configuration changes do not reconfigure self.
 * @param table Borrowed nonempty guarded table with stable descriptor; owner outlives connection.
 * @param input_stream Borrowed readable block of at least frames samples; owner outlives connection.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_table_fill_init_from_server(
    asig_table_fill *self,
    const asig_server *server,
    asig_table *table,
    const asig_stream *input_stream,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation or host calls.
 * @param self Initialized object with live providers; serialize edits and processing. Edits the connected table without changing its guard sample.
 */
void asig_table_fill_process(asig_table_fill *self);

/**
 * @brief Unregister and release storage; consumers must disconnect first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_table_fill_destroy(asig_table_fill *self);

/**
 * @brief Replace the borrowed table descriptor without resetting numerical history.
 * @param self Initialized object.
 * @param table Nonempty guarded table; owner outlives connection. Live edits/replacement are serialized with processing.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves connection.
 */
asig_status asig_table_fill_set_table(asig_table_fill *self, asig_table *table);

/**
 * @brief Replace the required borrowed input block without resetting history.
 * @param self Initialized object.
 * @param source Readable stream with at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves connection.
 */
asig_status asig_table_fill_set_input(asig_table_fill *self, const asig_stream *source);

/**
 * @brief Reset recording position to zero; play should call this before scheduling.
 * @param self Initialized object.
 */
void asig_table_fill_reset(asig_table_fill *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_TABLE_FILL_H
