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

/** @file s_delay.h
 * @brief Integer-sample delay without interpolation or feedback.
 */

#ifndef ASIG_S_DELAY_H
#define ASIG_S_DELAY_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Simple delay without interpolation.
 *
 * Keep initialized storage stable and serialize processing, setters and destruction.
 * Use base for scheduling and output arithmetic. Scalar delay defaults to 0.25 seconds.
 *
 * SDelay state with owned history and borrowed audio sources.
 */
typedef struct
{
    asig_object base; /**< Owned output, stream, configuration and arithmetic. */
    const asig_stream *input; /**< Borrowed input stream. */
    double delay; /**< Scalar delay, retained while a control stream is selected. */
    const asig_stream *delay_stream; /**< Borrowed per-sample control, or NULL. */
    asig_sample max_delay; /**< Maximum delay in seconds. */
    asig_sample one_over_sr; /**< One sample in seconds. */
    long size; /**< Circular history length in samples. */
    long in_count; /**< Next circular write position. */
    asig_sample *buffer; /**< Owned circular history and interpolation guards. */
} asig_s_delay;

/**
 * @brief Initialize inactive state with silent history, unit multiplication and zero addition.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples.
 * @param input Borrowed readable stream covering the block; its owner must remain alive.
 * @param max_delay Finite positive maximum delay in seconds, rounding to at least one history sample.
 * @param allocator Copied allocator callbacks or NULL for defaults; context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid dimensions/connections, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_s_delay_init(
    asig_s_delay *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    double max_delay,
    const asig_allocator *allocator
);

/**
 * @brief Initialize inactive state with silent history, unit multiplication and zero addition.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; snapshots its effective rate and block length without registration.
 * @param input Borrowed readable stream covering the block; its owner must remain alive.
 * @param max_delay Finite positive maximum delay in seconds, rounding to at least one history sample.
 * @param allocator Copied allocator callbacks or NULL for defaults; context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid dimensions/connections, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_s_delay_init_from_server(
    asig_s_delay *self,
    const asig_server *server,
    const asig_stream *input,
    double max_delay,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release owned memory; repeated calls on zero or failed state are safe.
 * @param self Initialized processor, zero/failed state or NULL. Disconnect output consumers before destruction.
 */
void asig_s_delay_destroy(asig_s_delay *self);

/**
 * @brief Clear history without changing the circular write position, sources or arithmetic.
 * @param self Initialized processor; borrowed providers must remain alive.
 */
void asig_s_delay_reset(asig_s_delay *self);

/**
 * @brief Process a complete block without allocation, then apply output arithmetic; ignores activity.
 * @param self Initialized processor; borrowed providers must remain alive and not overlap output.
 * Delay seconds are narrowed to sample precision, clamped, multiplied by base.sr and truncated toward zero
 * to an integer sample count. Zero samples pass current input through immediately while updating history.
 * Processing allocates no memory and writes exactly base.bufsize samples. Output and scheduling stream are
 * base.data and base.stream; both remain valid until destruction.
 */
void asig_s_delay_process(asig_s_delay *self);

/**
 * @brief Replace the source without clearing history.
 * @param self Initialized processor.
 * @param input Borrowed readable stream covering base.bufsize samples; must not alias output.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT leaving the previous source connected.
 */
asig_status asig_s_delay_set_input(asig_s_delay *self, const asig_stream *input);

/**
 * @brief Select scalar delay, disconnecting its stream and preserving history.
 * @param self Initialized processor.
 * @param value Delay in seconds, clamped to zero through max_delay; must not be NaN.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT preserving previous state.
 */
asig_status asig_s_delay_set_delay(asig_s_delay *self, double value);

/**
 * @brief Select per-sample delay control without clearing history.
 * @param self Initialized processor.
 * @param source Borrowed readable block-sized stream, or NULL to restore scalar mode.
 * Values use set_delay units and clamping. NaN delay samples use the minimum delay.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT preserving the previous connection.
 */
asig_status asig_s_delay_set_delay_stream(asig_s_delay *self, const asig_stream *source);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_S_DELAY_H
