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
 * @file new_matrix.h
 * @brief Owned two-dimensional sample storage.
 */
#ifndef ASIG_NEW_MATRIX_H
#define ASIG_NEW_MATRIX_H

#include "allocator.h"
#include "matrix.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Create a new matrix ready for recording.
 *
 * Optionally, the matrix can be filled with the contents of the `init` parameter.
 *
 * See asig_matrix_rec to write samples in the matrix.
 *
 * Matrix allocation owner; do not copy or move while connected to borrowers.
 */
typedef struct
{
    asig_matrix matrix; /**< Stable descriptor borrowed by readers and writers. */
    asig_allocator allocator; /**< Copied callbacks; host context must outlive the owner. */
    asig_sample *samples; /**< Owned contiguous guarded sample block. */
} asig_new_matrix;

/**
 * @brief Allocate zero-filled matrix samples, guards, and row pointers.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param width Positive logical column count accepted by asig_matrix_size_is_valid().
 * @param height Positive logical row count accepted by asig_matrix_size_is_valid().
 * @param allocator Callbacks to copy, or NULL for standard allocation. May point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_new_matrix_init(asig_new_matrix *self, size_t width, size_t height, const asig_allocator *allocator);

/**
 * @brief Replace storage transactionally while preserving the common logical rectangle.
 *
 * Unchanged dimensions are a no-op, including guards and cursor.
 * @param self Initialized owner; hosts serialize replacement with borrowers and release any external views.
 * @param width New positive logical column count.
 * @param height New positive logical row count.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY. Failure preserves all state.
 *     Success zeroes new cells and guards, keeps the descriptor address, and wraps shared cursor coordinates.
 */
asig_status asig_new_matrix_resize(asig_new_matrix *self, size_t width, size_t height);

/**
 * @brief Replace dimensions and logical samples transactionally, zeroing all guards.
 * @param self Initialized owner; hosts serialize replacement with all borrowers.
 * @param width New positive logical column count.
 * @param height New positive logical row count.
 * @param values Readable row-major array of width * height prepared samples.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY. Failure preserves all state.
 *     Success keeps the descriptor address and wraps shared cursor coordinates into the new dimensions.
 */
asig_status asig_new_matrix_replace(asig_new_matrix *self, size_t width, size_t height, const asig_sample *values);

/**
 * @brief Release storage and clear state; borrowers must be disconnected first.
 * @param self Initialized, destroyed, or zero-initialized owner; NULL is accepted.
 */
void asig_new_matrix_destroy(asig_new_matrix *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_NEW_MATRIX_H
