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

/** @file delay1.h
 * @brief One-sample delay with persistent input history.
 */

#ifndef ASIG_DELAY1_H
#define ASIG_DELAY1_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Delays a signal by one sample.
 *
 * Keep initialized storage stable and serialize processing, setters and destruction.
 * Use base for scheduling and output arithmetic. History starts at zero and persists across stop/play calls.
 *
 * Delay1 state with owned history and borrowed audio sources.
 */
typedef struct
{
    asig_object base; /**< Owned output, stream, configuration and arithmetic. */
    const asig_stream *input; /**< Borrowed input stream. */
    asig_sample x1; /**< Previous input sample. */
} asig_delay1;

/**
 * @brief Initialize inactive state with silent history, unit multiplication and zero addition.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples.
 * @param input Borrowed readable stream covering the block; its owner must remain alive.
 * @param allocator Copied allocator callbacks or NULL for defaults; context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid dimensions/connections, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_delay1_init(
    asig_delay1 *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Initialize inactive state with silent history, unit multiplication and zero addition.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; snapshots its effective rate and block length without registration.
 * @param input Borrowed readable stream covering the block; its owner must remain alive.
 * @param allocator Copied allocator callbacks or NULL for defaults; context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid dimensions/connections, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_delay1_init_from_server(
    asig_delay1 *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release owned memory; repeated calls on zero or failed state are safe.
 * @param self Initialized processor, zero/failed state or NULL. Disconnect output consumers before destruction.
 */
void asig_delay1_destroy(asig_delay1 *self);

/**
 * @brief Clear the previous-input sample without changing sources, output samples, scheduling or arithmetic.
 * @param self Initialized processor; borrowed providers must remain alive.
 */
void asig_delay1_reset(asig_delay1 *self);

/**
 * @brief Delay the input by exactly one sample, then apply output arithmetic; ignores stream activity.
 * @param self Initialized processor; borrowed providers must remain alive and not overlap output.
 * Processing allocates no memory and writes exactly base.bufsize samples. Output and scheduling stream are
 * base.data and base.stream; both remain valid until destruction. The last input sample becomes the first
 * output of the next processed block.
 */
void asig_delay1_process(asig_delay1 *self);

/**
 * @brief Replace the source without clearing history.
 * @param self Initialized processor.
 * @param input Borrowed readable stream covering base.bufsize samples; must not alias output.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT leaving the previous source connected.
 */
asig_status asig_delay1_set_input(asig_delay1 *self, const asig_stream *input);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_DELAY1_H
