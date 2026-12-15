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

/** @file balance.h
 * @brief Amplitude matching against a reference audio stream.
 */

#ifndef ASIG_BALANCE_H
#define ASIG_BALANCE_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Adjust rms power of an audio signal according to the rms power of another.
 *
 * The rms power of a signal is adjusted to match that of a comparator signal.
 *
 * Keep initialized storage at a stable address and serialize access. Borrowed source owners must
 * outlive their connections. Use the common base API for arithmetic, routing and scheduling.
 *
 * Owned amplitude-balancing processor with borrowed audio and control streams.
 */
typedef struct asig_balance
{
    asig_object base; /**< Owned output, stream, arithmetic and fixed configuration. */
    const asig_stream *input; /**< Borrowed signal whose amplitude is adjusted. */
    const asig_stream *input2; /**< Borrowed amplitude reference. */
    double freq; /**< Retained scalar follower cutoff in Hz, initially 10. */
    const asig_stream *freq_stream; /**< Borrowed per-sample cutoff control, or NULL for scalar mode. */
    asig_sample follow1; /**< Signal amplitude estimate, floored at 0.001 during processing. */
    asig_sample follow2; /**< Reference amplitude estimate. */
    asig_sample last_freq; /**< Cutoff used to compute the cached coefficient, initially -1 Hz. */
    asig_sample factor; /**< Cached envelope feedback coefficient. */
    void (*kernel)(struct asig_balance *self); /**< Cached scalar/audio cutoff processing callback. */
} asig_balance;

/**
 * @brief Initialize an inactive, unregistered processor with zero history and unit arithmetic.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive sample rate in Hz.
 * @param frames Positive processing block length in samples.
 * @param input Borrowed initialized signal with at least frames samples; keep alive while connected.
 * @param input2 Borrowed initialized reference with at least frames samples; keep alive while connected.
 * @param allocator Copied callbacks or NULL for defaults; its context must outlive the object.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid configuration/input, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_balance_init(
    asig_balance *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_stream *input2,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot a server's effective configuration without registering a stream.
 * @param self Uninitialized storage; safe to destroy on failure.
 * @param server Initialized server; later configuration changes do not affect self.
 * @param input Borrowed signal with at least the effective block length in samples.
 * @param input2 Borrowed reference with at least the effective block length in samples.
 * @param allocator Copied callbacks or NULL; context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY, as for the explicit initializer.
 */
asig_status asig_balance_init_from_server(
    asig_balance *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_stream *input2,
    const asig_allocator *allocator
);

/**
 * @brief Unregister, free output and clear state; repeated calls are safe.
 * @param self Initialized, zeroed or failed-init storage, or NULL. Disconnect consumers first.
 */
void asig_balance_destroy(asig_balance *self);

/**
 * @brief Replace the signal without resetting follower history.
 * @param self Initialized processor.
 * @param input Borrowed readable stream of at least base.bufsize samples, nonoverlapping with output.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT without changing the previous source.
 */
asig_status asig_balance_set_input(asig_balance *self, const asig_stream *input);

/**
 * @brief Replace the reference without resetting follower history.
 * @param self Initialized processor.
 * @param input2 Borrowed readable stream of at least base.bufsize samples, nonoverlapping with output.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT without changing the previous source.
 */
asig_status asig_balance_set_input2(asig_balance *self, const asig_stream *input2);

/**
 * @brief Store a scalar cutoff and disconnect the audio control without resetting history.
 * @param self Initialized processor.
 * @param value Cutoff in Hz, narrowed to sample precision during processing and floored at 0.1 Hz.
 * IEEE nonfinite values follow the filter equations and can propagate nonfinite output/history.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT for invalid storage.
 */
asig_status asig_balance_set_freq(asig_balance *self, double value);

/**
 * @brief Select per-sample follower cutoff control, preserving the scalar value and history.
 * @param self Initialized processor.
 * @param source Borrowed readable block of at least base.bufsize cutoff samples, or NULL to restore scalar.
 * Keep its descriptor and samples alive while connected. Units and value policy match set_freq.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT preserving the previous connection.
 */
asig_status asig_balance_set_freq_stream(asig_balance *self, const asig_stream *source);

/**
 * @brief Process one full block and apply base arithmetic without allocating.
 * @param self Initialized state with live input/control streams; direct calls ignore scheduling activity.
 * Output and scheduling stream are self->base.data and self->base.stream, valid until destruction.
 */
void asig_balance_process(asig_balance *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_BALANCE_H
