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

/** @file table_scan.h
 * @brief TableScan numerical processing and persistent state.
 */
#ifndef ASIG_TABLE_SCAN_H
#define ASIG_TABLE_SCAN_H

#include "object.h"
#include "server.h"
#include "table.h"
#include "interpolation.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Reads the content of a table in loop, without interpolation.
 *
 * A simple table reader, sample by sample, with wrap-around when reaching the end of the table.
 *
 * Initialize before use, keep storage stable and serialize all access. Borrowed owners outlive connections.
 * Stop/play retains numerical history unless the host explicitly resets it; initialization is unregistered.
 * Copies sequential logical table samples with wraparound and applies output arithmetic.
 * Table replacement retains position; resize normalizes an out-of-range position before lookup.
 * Reset clears only position. The table guard is not read.
 *
 * Owned TableScan with borrowed providers.
 */
typedef struct asig_table_scan
{
    asig_object base; /**< Owned output, arithmetic, scheduling and configuration snapshot. */
    void (*process)(struct asig_table_scan *self); /**< Cached generation kernel. */
    const asig_table *table; /**< Borrowed guarded table descriptor; owner outlives connection. */
    ptrdiff_t pointer_pos; /**< Retained phase in table samples. */
} asig_table_scan;

/**
 * @brief Initialize an inactive, unregistered TableScan with default controls and initial history.
 * @param self Uninitialized or destroyed stable storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocations must fit size_t.
 * @param table Borrowed nonempty guarded table with stable descriptor; owner outlives connection.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_table_scan_init(
    asig_table_scan *self,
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
asig_status asig_table_scan_init_from_server(
    asig_table_scan *self,
    const asig_server *server,
    const asig_table *table,
    const asig_allocator *allocator
);

/**
 * @brief Render one block without allocation or host calls.
 * @param self Initialized object with live providers; serialize edits and processing. Applies configured arithmetic after generation.
 */
void asig_table_scan_process(asig_table_scan *self);

/**
 * @brief Unregister and release storage; consumers must disconnect first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_table_scan_destroy(asig_table_scan *self);

/**
 * @brief Replace the borrowed table descriptor without resetting numerical history.
 * @param self Initialized object.
 * @param table Nonempty guarded table; owner outlives connection. Live edits/replacement are serialized with processing.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves connection.
 */
asig_status asig_table_scan_set_table(asig_table_scan *self, const asig_table *table);

/**
 * @brief Reset the oscillator position; other history and scheduling remain unchanged.
 * @param self Initialized object.
 */
void asig_table_scan_reset(asig_table_scan *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_TABLE_SCAN_H
