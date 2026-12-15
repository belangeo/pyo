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
 * @file matrix.h
 * @brief Shared two-dimensional sample storage and numerical operations.
 */
#ifndef ASIG_MATRIX_H
#define ASIG_MATRIX_H

#include "types.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Shares two-dimensional sample data between matrix readers, recorders and editors.
 *
 * Each of height + 1 rows contains width + 1 samples, including a guard row and column.
 * Owners serialize edits, replacement, and processing and outlive all borrowers. Do not move
 * a connected descriptor. Operations preserve their individual guard-update behavior.
 *
 * Borrowed matrix descriptor with a stable address and shared recording cursor.
 */
typedef struct
{
    asig_sample **data; /**< Borrowed writable rows, including guards. */
    size_t width; /**< Positive logical column count. */
    size_t height; /**< Positive logical row count. */
    size_t x_pointer; /**< Shared next recording column. */
    size_t y_pointer; /**< Shared next recording row. */
} asig_matrix;

/**
 * @brief Validate logical dimensions and guarded storage sizes without allocation.
 * @param width Logical column count.
 * @param height Logical row count.
 * @retval 1 Dimensions and guard offsets are positive and representable as int,
 *     their logical product fits INT_MAX for legacy consumers,
 *     and guarded samples and row pointers fit size_t allocation limits.
 * @retval 0 Dimensions exceed one of these limits.
 */
int asig_matrix_size_is_valid(size_t width, size_t height);

/**
 * @brief Check a borrowed matrix descriptor without reading its samples.
 * @param self Descriptor to inspect, or NULL; valid descriptors have height + 1 allocated rows.
 * @retval 1 The descriptor has row storage and valid dimensions.
 * @retval 0 The descriptor or storage is NULL, or dimensions are invalid.
 */
int asig_matrix_is_valid(const asig_matrix *self);

/**
 * @brief Replace logical samples from a prepared row-major array; guards and cursor are unchanged.
 * @param self Initialized writable matrix.
 * @param values Readable array of width * height samples; must not overlap destination storage.
 */
void asig_matrix_set(asig_matrix *self, const asig_sample *values);

/**
 * @brief Write one logical cell and update its legacy edge guard.
 *
 * Coordinates outside the logical dimensions leave samples, guards, and the cursor unchanged.
 *
 * @param self Initialized writable matrix.
 * @param x Column index; values greater than or equal to width are ignored.
 * @param y Row index; values greater than or equal to height are ignored.
 * @param value Sample to store. The corner updates only the corner guard; other edge guards are unchanged.
 */
void asig_matrix_put(asig_matrix *self, size_t x, size_t y, asig_sample value);

/**
 * @brief Read a logical cell with bounds checking.
 * @param self Initialized readable matrix.
 * @param x Column index; values greater than or equal to width are outside the matrix.
 * @param y Row index; values greater than or equal to height are outside the matrix.
 * @return Stored sample, or zero if either coordinate is outside the logical dimensions.
 */
asig_sample asig_matrix_get(const asig_matrix *self, size_t x, size_t y);

/**
 * @brief Read with periodic normalized coordinates and bilinear interpolation, including guards.
 * @param self Initialized readable matrix with accessible guards.
 * @param x Horizontal position in cycles; finite values wrap modulo one.
 * @param y Vertical position in cycles; finite values wrap modulo one.
 * @return Interpolated sample, or zero if a coordinate or scaled position is nonfinite.
 */
asig_sample asig_matrix_interpolate(const asig_matrix *self, asig_sample x, asig_sample y);

/**
 * @brief Normalize using the existing peak scan and scale logical samples and guards.
 * @param self Initialized writable matrix. Peak scanning seeds from (0, 0), then excludes row/column zero.
 * @param level Requested peak amplitude; usually zero through one. Silent scanned peaks are unchanged.
 */
void asig_matrix_normalize(asig_matrix *self, asig_sample level);

/**
 * @brief Get the temporary sample count needed by asig_matrix_blur without allocating.
 * @param self Initialized readable matrix with dimensions accepted by asig_matrix_size_is_valid().
 * @return Zero if either dimension is below three; otherwise 3 * (width - 2) samples.
 */
size_t asig_matrix_blur_scratch_size(const asig_matrix *self);

/**
 * @brief Apply a normalized 3-by-3 Gaussian blur to interior cells.
 *
 * Uses weights [1, 2, 1] / 4 on each axis, equivalent to the outer product divided by 16.
 * Outer logical rows/columns, guards, and the recording cursor are unchanged. Finite constant
 * fields are preserved exactly. Two separable passes use sample-precision intermediate rows.
 * @param self Initialized writable matrix; dimensions below three leave samples unchanged.
 * @param scratch Writable temporary array of at least asig_matrix_blur_scratch_size(self) samples,
 *     disjoint from matrix storage. May be NULL when the required count is zero. No allocation occurs.
 */
void asig_matrix_blur(asig_matrix *self, asig_sample *scratch);

/**
 * @brief Boost contrast and clip logical samples; guards and cursor are unchanged.
 * @param self Initialized writable matrix.
 * @param minimum Lower clipping level, no greater than maximum.
 * @param maximum Upper clipping level.
 * @param boost Contrast amount relative to the midpoint, which retains float precision in either build.
 */
void asig_matrix_boost(asig_matrix *self, asig_sample minimum, asig_sample maximum, asig_sample boost);

/**
 * @brief Fill logical samples with a modulated sinusoidal terrain; guards and cursor are unchanged.
 * @param self Initialized writable matrix.
 * @param frequency Horizontal sinusoidal frequency in cycles per row.
 * @param phase Phase modulation increment per row in radians.
 */
void asig_matrix_sine_terrain(asig_matrix *self, asig_sample frequency, asig_sample phase);

/**
 * @brief Write sequential samples in row-major order, wrapping at the logical dimensions.
 * @param self Initialized writable matrix; owns the shared recording cursor and legacy guard updates.
 * @param input Readable array of frames samples.
 * @param frames Nonnegative sample count. No allocation occurs.
 */
void asig_matrix_record_chunk(asig_matrix *self, const asig_sample *input, int frames);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_MATRIX_H
