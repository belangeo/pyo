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

/**
 * @file data_table.h
 * @brief Owned sample storage for data tables.
 */
#ifndef ASIG_DATA_TABLE_H
#define ASIG_DATA_TABLE_H

#include "allocator.h"
#include "server.h"
#include "table.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Create an empty table ready for data recording.
 *
 * See asig_table_rec to write samples in the table.
 *
 * Owns one table allocation; do not copy or move initialized instances.
 */
typedef struct
{
    asig_table table; /**< Descriptor borrowed by readers and writers. */
    asig_allocator allocator; /**< Copied allocator; its context must outlive this object. */
} asig_data_table;

/**
 * @brief Allocate a zero-filled table and guard sample.
 *
 * @param self Uninitialized or destroyed object storage.
 * @param size Positive logical sample count, no greater than PTRDIFF_MAX.
 * @param sampling_rate Finite positive sampling rate in Hz.
 * @param allocator Allocator to copy, or NULL for the standard allocator.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_data_table_init(
    asig_data_table *self,
    size_t size,
    double sampling_rate,
    const asig_allocator *allocator
);

/**
 * @brief Allocate a table using the server's effective sampling rate.
 *
 * The rate is a snapshot; subsequent server configuration changes do not alter it.
 *
 * @param self Uninitialized object storage.
 * @param size Positive logical sample count, no greater than PTRDIFF_MAX.
 * @param server Initialized native server; no ownership is taken.
 * @param allocator Allocator to copy, or NULL for the standard allocator.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_data_table_init_from_server(
    asig_data_table *self,
    size_t size,
    const asig_server *server,
    const asig_allocator *allocator
);

/**
 * @brief Release owned samples and clear the descriptor.
 *
 * Disconnect borrowers and release exported host buffers before destruction.
 *
 * @param self Initialized, destroyed, or zero-initialized object; NULL is accepted.
 */
void asig_data_table_destroy(asig_data_table *self);

/**
 * @brief Replace the allocation while retaining the descriptor address.
 *
 * Preserves the common prefix, zeroes new samples, and sets the guard to sample zero.
 * Hosts must serialize this call with borrowers and must reject resizing exported storage.
 *
 * @param self Initialized owner with no outstanding exported buffers.
 * @param size Positive new logical sample count, no greater than PTRDIFF_MAX.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure preserves the table.
 */
asig_status asig_data_table_resize(asig_data_table *self, size_t size);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_DATA_TABLE_H
