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
 * @file pol_to_car.h
 * @brief Paired pol to car conversion.
 */
#ifndef ASIG_POL_TO_CAR_H
#define ASIG_POL_TO_CAR_H

#include "multi_output.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Named components of a pol to car conversion. */
typedef enum
{
    ASIG_POL_TO_CAR_REAL = 0, /**< Real samples. */
    ASIG_POL_TO_CAR_IMAG = 1 /**< Imag samples; phase uses radians. */
} asig_pol_to_car_output;

/**
 * @brief Performs the polar to cartesian conversion.
 *
 * The Polar system locates the point by measuring the straight line distance, usually denoted by R, from
 * the origin to the point and the angle of an imaginary line from the origin to the point measured
 * counterclockwise from the positive X axis.
 *
 * The Cartesian system locates points on a plane by measuring the horizontal and vertical distances from
 * an arbitrary origin to a point. These are usually denoted as a pair of values (X,Y).
 *
 * Owned paired conversion with borrowed inputs; do not move while connected.
 */
typedef struct
{
    asig_multi_output base; /**< Owned scheduling and two stable raw outputs. */
    const asig_stream *mag; /**< Borrowed mag input block. */
    const asig_stream *angle; /**< Borrowed angle input block. */
} asig_pol_to_car;

/**
 * @brief Initialize an inactive paired converter without registering any stream.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples.
 * @param mag Borrowed readable stream of at least frames samples; owner must outlive connection.
 * @param angle Borrowed readable stream of at least frames samples; owner must outlive connection.
 * @param allocator Callbacks to copy, or NULL for standard allocation; may point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_pol_to_car_init(
    asig_pol_to_car *self,
    double sample_rate,
    int frames,
    const asig_stream *mag,
    const asig_stream *angle,
    const asig_allocator *allocator
);

/**
 * @brief Initialize using a snapshot of effective server configuration without registration.
 * @param self Uninitialized or destroyed storage.
 * @param server Initialized server; no ownership is taken.
 * @param mag Borrowed readable stream matching the effective block size.
 * @param angle Borrowed readable stream matching the effective block size.
 * @param allocator Callbacks to copy, or NULL for standard allocation.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_pol_to_car_init_from_server(
    asig_pol_to_car *self,
    const asig_server *server,
    const asig_stream *mag,
    const asig_stream *angle,
    const asig_allocator *allocator
);

/**
 * @brief Compute both raw outputs from the same input block without allocating or applying arithmetic.
 * @param self Initialized converter with live borrowed inputs; hosts serialize processing and edits.
 */
void asig_pol_to_car_process(asig_pol_to_car *self);

/**
 * @brief Get a raw named component without advancing the converter.
 * @param self Initialized converter, or NULL.
 * @param output Named component selector.
 * @return Borrowed readable descriptor, or NULL for an invalid converter/selector. Keep the converter
 *     alive until all consumers disconnect; contents change at the next producer block.
 */
const asig_stream *asig_pol_to_car_get_output(const asig_pol_to_car *self, asig_pol_to_car_output output);

/**
 * @brief Replace both borrowed input connections atomically.
 * @param self Initialized converter.
 * @param mag Readable stream of at least base.bufsize samples, kept alive while connected.
 * @param angle Readable stream of at least base.bufsize samples, kept alive while connected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves both connections.
 */
asig_status asig_pol_to_car_set_inputs(asig_pol_to_car *self, const asig_stream *mag, const asig_stream *angle);

/**
 * @brief Unregister and free producer storage; consumers must disconnect first.
 * @param self Initialized, zero-initialized, or destroyed converter; NULL is accepted.
 */
void asig_pol_to_car_destroy(asig_pol_to_car *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_POL_TO_CAR_H
