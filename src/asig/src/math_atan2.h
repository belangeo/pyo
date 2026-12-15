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
 * @file math_atan2.h
 * @brief Four-quadrant arctangent of b / a in radians.
 */
#ifndef ASIG_MATH_ATAN2_H
#define ASIG_MATH_ATAN2_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Forward declaration for the binary math processor. */
typedef struct asig_math_atan2 asig_math_atan2;

/**
 * @brief Computes the principal value of the arc tangent of b/a.
 *
 * Computes the principal value of the arc tangent of b/a, using the signs of both arguments to determine
 * the quadrant of the return value.
 *
 * Do not move initialized objects. Hosts serialize edits, processing and destruction. Keep all connected
 * stream owners alive until disconnection. Use the common base API for output arithmetic and scheduling.
 *
 * Owned binary math processor with borrowed parameter streams.
 */
struct asig_math_atan2
{
    asig_object base; /**< Owned output, stream, arithmetic, and fixed configuration. */
    double b; /**< Scalar b, retained in double precision until processing. */
    double a; /**< Scalar a, retained in double precision until processing. */
    const asig_stream *b_stream; /**< Borrowed b control, or NULL in scalar mode. */
    const asig_stream *a_stream; /**< Borrowed a control, or NULL in scalar mode. */
    void (*kernel)(asig_math_atan2 *self); /**< Cached dispatch selected by the control setters. */
};

/**
 * @brief Initialize an inactive, unregistered processor with zero output and unit arithmetic.
 *
 * Defaults are b=1 and a=1. Processing narrows each scalar to sample precision.
 * Signed zeros, infinities, and NaNs follow the precision-selected C atan2 function.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples.
 * @param allocator Callbacks to copy, or NULL for standard allocation; context must outlive the object.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_math_atan2_init(
    asig_math_atan2 *self,
    double sample_rate,
    int frames,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from a snapshot of effective server configuration without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server, whose effective rate and block length are copied.
 * @param allocator Callbacks to copy, or NULL for standard allocation.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_math_atan2_init_from_server(
    asig_math_atan2 *self,
    const asig_server *server,
    const asig_allocator *allocator
);

/**
 * @brief Generate one complete block and apply common arithmetic without allocating.
 * @param self Initialized processor with live borrowed controls; direct calls ignore activity flags.
 */
void asig_math_atan2_process(asig_math_atan2 *self);

/**
 * @brief Unregister and free owned output; consumers must disconnect first.
 * @param self Initialized, zero-initialized, or failed-initialization state; NULL is accepted.
 */
void asig_math_atan2_destroy(asig_math_atan2 *self);

/**
 * @brief Set a scalar b and disconnect its audio-rate source without resetting output.
 * @param self Initialized processor.
 * @param value Scalar control; nonfinite values retain the underlying C math semantics.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT for NULL self; failure preserves state.
 */
asig_status asig_math_atan2_set_b(asig_math_atan2 *self, double value);

/**
 * @brief Connect an audio-rate b without resetting the output.
 * @param self Initialized processor.
 * @param source Borrowed readable stream of at least base.bufsize samples, kept alive while connected;
 *     storage must not overlap the output. NULL restores the retained scalar.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid streams preserve the previous control and dispatch.
 */
asig_status asig_math_atan2_set_b_stream(asig_math_atan2 *self, const asig_stream *source);

/**
 * @brief Set a scalar a and disconnect its audio-rate source without resetting output.
 * @param self Initialized processor.
 * @param value Scalar control; nonfinite values retain the underlying C math semantics.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT for NULL self; failure preserves state.
 */
asig_status asig_math_atan2_set_a(asig_math_atan2 *self, double value);

/**
 * @brief Connect an audio-rate a without resetting the output.
 * @param self Initialized processor.
 * @param source Borrowed readable stream of at least base.bufsize samples, kept alive while connected;
 *     storage must not overlap the output. NULL restores the retained scalar.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid streams preserve the previous control and dispatch.
 */
asig_status asig_math_atan2_set_a_stream(asig_math_atan2 *self, const asig_stream *source);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_MATH_ATAN2_H
