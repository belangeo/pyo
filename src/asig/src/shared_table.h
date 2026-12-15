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

/** @file shared_table.h
 * @brief POSIX shared-memory table ownership.
 */
#ifndef ASIG_SHARED_TABLE_H
#define ASIG_SHARED_TABLE_H

#include "data_table.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Create an inter-process shared memory table.
 *
 * This table uses the given name to open an internal shared memory object, used as the data memory of
 * the table. Two or more tables from different processes, if they use the same name, can read and write
 * to the same memory space.
 *
 * @note SharedTable is not implemented yet for Windows (unix only).
 *
 * Owns table storage and configuration; do not move or copy initialized objects.
 */
typedef struct
{
    asig_data_table storage; /**< Table descriptor and allocator. */
    char *name; /**< Owned shared-memory name, or NULL before open. */
    int create; /**< Nonzero when destruction must unlink the name. */
} asig_shared_table;

/**
 * @brief Map an existing POSIX shared-memory table or create and clear one.
 * @param self Uninitialized or destroyed owner; failed initialization is safe to destroy.
 * @param name NUL-terminated POSIX shared-memory name, copied during initialization.
 * @param create Nonzero to create/truncate, clear and unlink on destruction; zero to open an existing object.
 * @param size Positive logical sample count; mapped storage also contains one guard sample.
 * @param sampling_rate Finite positive sample rate in Hz, stored in the local descriptor.
 * @param allocator Copied allocator for the name or NULL for default; context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, ASIG_OUT_OF_MEMORY, ASIG_IO_ERROR, or ASIG_UNSUPPORTED_FORMAT on Windows.
 *
 * The storage allocation is a mapping: do not resize it with asig_data_table_resize or destroy it with
 * asig_data_table_destroy. Processes must agree on sample precision and size and synchronize access themselves.
 */
asig_status asig_shared_table_init(
    asig_shared_table *self,
    const char *name,
    int create,
    size_t size,
    double sampling_rate,
    const asig_allocator *allocator
);

/**
 * @brief Unmap samples, release the copied name and unlink creator-owned shared memory.
 * @param self Initialized, zero-initialized or destroyed storage; NULL is accepted.
 * Disconnect all local borrowers and release buffer exports first. Existing mappings in other processes survive unlink.
 */
void asig_shared_table_destroy(asig_shared_table *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_SHARED_TABLE_H
