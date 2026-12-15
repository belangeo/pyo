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
 * @file math_pow.h
 * @brief Power of a base raised to an exponent.
 */
#ifndef ASIG_MATH_POW_H
#define ASIG_MATH_POW_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Forward declaration for the binary math processor. */
typedef struct asig_math_pow asig_math_pow;

/**
 * @brief Performs a power function on audio signal.
 *
 * Do not move initialized objects. Hosts serialize edits, processing and destruction. Keep all connected
 * stream owners alive until disconnection. Use the common base API for output arithmetic and scheduling.
 *
 * Owned binary math processor with borrowed parameter streams.
 */
struct asig_math_pow
{
    asig_object base; /**< Owned output, stream, arithmetic, and fixed configuration. */
    double base_value; /**< Scalar base, retained in double precision until processing. */
    double exponent; /**< Scalar exponent, retained in double precision until processing. */
    const asig_stream *base_stream; /**< Borrowed base control, or NULL in scalar mode. */
    const asig_stream *exponent_stream; /**< Borrowed exponent control, or NULL in scalar mode. */
    void (*kernel)(asig_math_pow *self); /**< Cached dispatch selected by the control setters. */
};

/**
 * @brief Initialize an inactive, unregistered processor with zero output and unit arithmetic.
 *
 * Defaults are base=10 and exponent=1. Processing narrows each scalar to sample precision.
 * Domain and overflow behavior follow the precision-selected C pow function; results may be NaN or infinite.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples.
 * @param allocator Callbacks to copy, or NULL for standard allocation; context must outlive the object.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_math_pow_init(asig_math_pow *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Initialize from a snapshot of effective server configuration without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server, whose effective rate and block length are copied.
 * @param allocator Callbacks to copy, or NULL for standard allocation.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_math_pow_init_from_server(
    asig_math_pow *self,
    const asig_server *server,
    const asig_allocator *allocator
);

/**
 * @brief Generate one complete block and apply common arithmetic without allocating.
 * @param self Initialized processor with live borrowed controls; direct calls ignore activity flags.
 */
void asig_math_pow_process(asig_math_pow *self);

/**
 * @brief Unregister and free owned output; consumers must disconnect first.
 * @param self Initialized, zero-initialized, or failed-initialization state; NULL is accepted.
 */
void asig_math_pow_destroy(asig_math_pow *self);

/**
 * @brief Set a scalar base and disconnect its audio-rate source without resetting output.
 * @param self Initialized processor.
 * @param value Scalar control; nonfinite values retain the underlying C math semantics.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT for NULL self; failure preserves state.
 */
asig_status asig_math_pow_set_base(asig_math_pow *self, double value);

/**
 * @brief Connect an audio-rate base without resetting the output.
 * @param self Initialized processor.
 * @param source Borrowed readable stream of at least base.bufsize samples, kept alive while connected;
 *     storage must not overlap the output. NULL restores the retained scalar.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid streams preserve the previous control and dispatch.
 */
asig_status asig_math_pow_set_base_stream(asig_math_pow *self, const asig_stream *source);

/**
 * @brief Set a scalar exponent and disconnect its audio-rate source without resetting output.
 * @param self Initialized processor.
 * @param value Scalar control; nonfinite values retain the underlying C math semantics.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT for NULL self; failure preserves state.
 */
asig_status asig_math_pow_set_exponent(asig_math_pow *self, double value);

/**
 * @brief Connect an audio-rate exponent without resetting the output.
 * @param self Initialized processor.
 * @param source Borrowed readable stream of at least base.bufsize samples, kept alive while connected;
 *     storage must not overlap the output. NULL restores the retained scalar.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid streams preserve the previous control and dispatch.
 */
asig_status asig_math_pow_set_exponent_stream(asig_math_pow *self, const asig_stream *source);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_MATH_POW_H
