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
 * @file table.h
 * @brief Shared sample table descriptors and numerical operations.
 */
#ifndef ASIG_TABLE_H
#define ASIG_TABLE_H

#include "types.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief One breakpoint, with a sample index and a sample-precision amplitude. */
typedef struct
{
    ptrdiff_t position; /**< Position in samples, from zero through logical table size. */
    asig_sample value; /**< Breakpoint amplitude. */
} asig_table_point;

/**
 * @brief Shares single-channel sample data between table readers, recorders and editors.
 *
 * Storage must contain size logical samples followed by one accessible guard sample.
 * The owner controls allocation and must outlive every borrower. Hosts serialize edits,
 * storage replacement, and rendering. Raw edits do not automatically refresh the guard;
 * operations preserve their documented guard behavior. Do not move a connected descriptor.
 *
 * Borrowed, single-channel table descriptor with a stable address.
 */
typedef struct
{
    asig_sample *data; /**< Borrowed writable samples, including one guard sample. */
    size_t size; /**< Positive logical length in samples. */
    double sampling_rate; /**< Sampling rate recorded when the table is created, in Hz. */
    size_t pointer; /**< Shared sequential recording position. */
    asig_sample feedback; /**< Shared recording feedback; initially zero. */
} asig_table;

/** @brief Arithmetic operations for scalar or array table edits. */
typedef enum
{
    ASIG_TABLE_ADD, /**< Add operands. */
    ASIG_TABLE_SUB, /**< Subtract operands. */
    ASIG_TABLE_MUL, /**< Multiply by operands. */
    ASIG_TABLE_DIV /**< Divide by operands with near-zero clamping. */
} asig_table_operation;

/** @brief Amplitude curves for table fades. */
typedef enum
{
    ASIG_TABLE_FADE_LINEAR = 0, /**< Linear ramp. */
    ASIG_TABLE_FADE_SQRT = 1, /**< Square root of a linear ramp. */
    ASIG_TABLE_FADE_SINE = 2, /**< Quarter-sine ramp. */
    ASIG_TABLE_FADE_SQUARED = 3 /**< Square of a linear ramp. */
} asig_table_fade_shape;

/**
 * @brief Check whether a logical table length supports sample storage and signed offsets.
 *
 * A valid length is positive, no greater than PTRDIFF_MAX, and permits allocating the logical
 * samples plus one guard sample without overflowing size_t. This does not allocate memory or
 * guarantee that an allocation of that size will succeed.
 *
 * @param size Logical sample count to inspect.
 * @retval 1 The length satisfies all table size limits.
 * @retval 0 The length is zero or exceeds a table size limit.
 */
int asig_table_size_is_valid(size_t size);

/**
 * @brief Initialize a borrowed table descriptor without allocating.
 *
 * Sets recording pointer and feedback to zero. The caller owns and validates the storage.
 *
 * @param table Descriptor storage.
 * @param data Borrowed array of size + 1 samples.
 * @param size Positive logical sample count, no greater than PTRDIFF_MAX.
 * @param sampling_rate Finite positive sampling rate in Hz.
 */
void asig_table_init(asig_table *table, asig_sample *data, size_t size, double sampling_rate);

/**
 * @brief Replace all logical samples and copy sample zero into the guard.
 *
 * @param table Initialized writable table.
 * @param data Readable array of at least table->size samples; may alias the table.
 */
void asig_table_set(asig_table *table, const asig_sample *data);

/**
 * @brief Copy a sample range in forward order with destination bounds checking.
 *
 * Overlapping ranges preserve forward-copy behavior. The guard is unchanged.
 * If the destination range exceeds the logical table length, no samples are copied.
 *
 * @param table Initialized destination.
 * @param source Initialized source; may be the destination.
 * @param source_pos Source offset in samples; the source range must fit in source->size.
 * @param destination_pos Nonnegative destination offset in samples.
 * @param length Sample count; zero copies no samples.
 */
void asig_table_copy(
    asig_table *table,
    const asig_table *source,
    size_t source_pos,
    size_t destination_pos,
    size_t length
);

/**
 * @brief Apply scalar or sample-wise arithmetic and refresh the guard.
 *
 * Division clamps operand magnitudes below 1e-24, retaining their sign.
 *
 * @param table Initialized destination.
 * @param data Readable values, or NULL for scalar mode.
 * @param length Array length; only the common prefix is changed in array mode.
 * @param scalar Scalar operand, converted to sample precision.
 * @param operation Addition, subtraction, multiplication, or division.
 */
void asig_table_arithmetic(
    asig_table *table,
    const asig_sample *data,
    size_t length,
    double scalar,
    asig_table_operation operation
);

/**
 * @brief Apply arithmetic from double-precision control values and refresh the guard.
 *
 * Addition, subtraction, and multiplication retain double-precision operands until the
 * result is stored. Division converts each divisor to sample precision before clamping
 * magnitudes below 1e-24. Only the common prefix is changed.
 *
 * @param table Initialized writable destination.
 * @param values Readable array of length double values.
 * @param length Nonnegative number of values.
 * @param operation Arithmetic operation to apply.
 */
void asig_table_arithmetic_values(
    asig_table *table,
    const double *values,
    size_t length,
    asig_table_operation operation
);

/**
 * @brief Zero the logical samples.
 *
 * Leaves the guard unchanged.
 *
 * @param table Initialized writable table with positive length.
 */
void asig_table_reset(asig_table *table);

/**
 * @brief Normalize the peak amplitude.
 *
 * Scales logical samples and the guard; a silent table is unchanged.
 *
 * @param table Initialized writable table with positive length.
 * @param level Requested peak amplitude; usually between zero and one.
 */
void asig_table_normalize(asig_table *table, asig_sample level);

/**
 * @brief Apply a DC-blocking filter.
 *
 * Processes logical samples and the guard with zero initial filter state.
 *
 * @param table Initialized writable table with positive length.
 */
void asig_table_remove_dc(asig_table *table);

/**
 * @brief Reverse logical samples and refresh the guard.
 *
 * @param table Initialized writable table with positive length.
 */
void asig_table_reverse(asig_table *table);

/**
 * @brief Negate all samples, including the guard.
 *
 * @param table Initialized writable table with positive length.
 */
void asig_table_invert(asig_table *table);

/**
 * @brief Rectify all samples, including the guard.
 *
 * @param table Initialized writable table with positive length.
 */
void asig_table_rectify(asig_table *table);

/**
 * @brief Scale positive and negative samples separately.
 *
 * Includes the guard.
 *
 * @param table Initialized writable table with positive length.
 * @param positive Gain for nonnegative samples.
 * @param negative Gain for negative samples.
 */
void asig_table_bipolar_gain(asig_table *table, asig_sample positive, asig_sample negative);

/**
 * @brief Apply a power to samples, including the guard.
 *
 * Retains the sign of negative input when the power result is positive.
 *
 * @param table Initialized writable table with positive length.
 * @param exponent Power exponent; negative bases follow the selected C math precision.
 */
void asig_table_power(asig_table *table, asig_sample exponent);

/**
 * @brief Apply a one-pole lowpass with zero initial state.
 *
 * Processes the guard too. The supplied rate need not equal the table creation rate.
 *
 * @param table Initialized writable table with positive length.
 * @param frequency Cutoff frequency in Hz.
 * @param sampling_rate Current host sampling rate in Hz; finite and positive.
 */
void asig_table_lowpass(asig_table *table, asig_sample frequency, double sampling_rate);

/**
 * @brief Apply a fade to a logical sample range.
 *
 * An empty fade or a rounded length outside the table is a no-op. The guard is unchanged.
 *
 * @param table Initialized writable table with positive length.
 * @param duration Fade duration in seconds.
 * @param shape Fade amplitude curve; unrecognized values use ASIG_TABLE_FADE_LINEAR.
 * @param fade_out Zero for fade in; nonzero for fade out.
 * @param sampling_rate Current host sampling rate in Hz; finite and positive.
 */
void asig_table_fade(
    asig_table *table,
    asig_sample duration,
    asig_table_fade_shape shape,
    int fade_out,
    double sampling_rate
);

/**
 * @brief Rotate logical samples and refresh the guard.
 *
 * @param table Initialized writable table with positive length.
 * @param position Signed rotation in samples; positive values rotate left.
 */
void asig_table_rotate(asig_table *table, ptrdiff_t position);

/**
 * @brief Record sequential samples using the shared pointer and feedback.
 *
 * Wraps at the logical length and refreshes the guard on wrap.
 *
 * @param table Initialized writable table with positive length.
 * @param data Readable array of frames samples.
 * @param frames Nonnegative sample count.
 */
void asig_table_record_chunk(asig_table *table, const asig_sample *data, int frames);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_TABLE_H
