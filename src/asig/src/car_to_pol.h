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
 * @file car_to_pol.h
 * @brief Paired car to pol conversion.
 */
#ifndef ASIG_CAR_TO_POL_H
#define ASIG_CAR_TO_POL_H

#include "multi_output.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Named components of a car to pol conversion. */
typedef enum
{
    ASIG_CAR_TO_POL_MAG = 0, /**< Mag samples. */
    ASIG_CAR_TO_POL_ANGLE = 1 /**< Angle samples; phase uses radians. */
} asig_car_to_pol_output;

/**
 * @brief Performs the cartesian to polar conversion.
 *
 * The Cartesian system locates points on a plane by measuring the horizontal and vertical distances from
 * an arbitrary origin to a point. These are usually denoted as a pair of values (X,Y).
 *
 * The Polar system locates the point by measuring the straight line distance, usually denoted by R, from
 * the origin to the point and the angle of an imaginary line from the origin to the point measured
 * counterclockwise from the positive X axis.
 *
 * Owned paired conversion with borrowed inputs; do not move while connected.
 */
typedef struct
{
    asig_multi_output base; /**< Owned scheduling and two stable raw outputs. */
    const asig_stream *real; /**< Borrowed real input block. */
    const asig_stream *imag; /**< Borrowed imag input block. */
} asig_car_to_pol;

/**
 * @brief Initialize an inactive paired converter without registering any stream.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples.
 * @param real Borrowed readable stream of at least frames samples; owner must outlive connection.
 * @param imag Borrowed readable stream of at least frames samples; owner must outlive connection.
 * @param allocator Callbacks to copy, or NULL for standard allocation; may point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_car_to_pol_init(
    asig_car_to_pol *self,
    double sample_rate,
    int frames,
    const asig_stream *real,
    const asig_stream *imag,
    const asig_allocator *allocator
);

/**
 * @brief Initialize using a snapshot of effective server configuration without registration.
 * @param self Uninitialized or destroyed storage.
 * @param server Initialized server; no ownership is taken.
 * @param real Borrowed readable stream matching the effective block size.
 * @param imag Borrowed readable stream matching the effective block size.
 * @param allocator Callbacks to copy, or NULL for standard allocation.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_car_to_pol_init_from_server(
    asig_car_to_pol *self,
    const asig_server *server,
    const asig_stream *real,
    const asig_stream *imag,
    const asig_allocator *allocator
);

/**
 * @brief Compute both raw outputs from the same input block without allocating or applying arithmetic.
 * @param self Initialized converter with live borrowed inputs; hosts serialize processing and edits.
 */
void asig_car_to_pol_process(asig_car_to_pol *self);

/**
 * @brief Get a raw named component without advancing the converter.
 * @param self Initialized converter, or NULL.
 * @param output Named component selector.
 * @return Borrowed readable descriptor, or NULL for an invalid converter/selector. Keep the converter
 *     alive until all consumers disconnect; contents change at the next producer block.
 */
const asig_stream *asig_car_to_pol_get_output(const asig_car_to_pol *self, asig_car_to_pol_output output);

/**
 * @brief Replace both borrowed input connections atomically.
 * @param self Initialized converter.
 * @param real Readable stream of at least base.bufsize samples, kept alive while connected.
 * @param imag Readable stream of at least base.bufsize samples, kept alive while connected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves both connections.
 */
asig_status asig_car_to_pol_set_inputs(asig_car_to_pol *self, const asig_stream *real, const asig_stream *imag);

/**
 * @brief Unregister and free producer storage; consumers must disconnect first.
 * @param self Initialized, zero-initialized, or destroyed converter; NULL is accepted.
 */
void asig_car_to_pol_destroy(asig_car_to_pol *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_CAR_TO_POL_H
