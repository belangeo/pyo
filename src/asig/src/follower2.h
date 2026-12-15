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

/** @file follower2.h
 * @brief Rectified-input envelope analysis.
 */

#ifndef ASIG_FOLLOWER2_H
#define ASIG_FOLLOWER2_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Envelope processor with owned output and borrowed sources.
 * Keep initialized storage and connected streams alive at stable addresses.
 * Serialize processing and mutation. Use setters rather than editing control fields.
 */
typedef struct asig_follower2 asig_follower2;

/**
 * @brief Envelope follower with different attack and release times.
 *
 * Output signal is the continuous mean amplitude of an input signal.
 *
 * Public processor state; destroy before reinitializing.
 */
struct asig_follower2
{
    asig_object base; /**< Owned output, stream, arithmetic and immutable configuration. */
    const asig_stream *input; /**< Borrowed input, valid for at least base.bufsize samples. */
    double risetime; /**< Stored scalar control; see its setter for units. */
    const asig_stream *risetime_stream; /**< Borrowed audio control, or NULL for scalar mode. */
    double falltime; /**< Stored scalar control; see its setter for units. */
    const asig_stream *falltime_stream; /**< Borrowed audio control, or NULL for scalar mode. */
    asig_sample follow; /**< Current rectified-input envelope sample. */
    asig_sample last_risetime; /**< Cached rise time used for coefficient calculation, in seconds. */
    asig_sample last_falltime; /**< Cached fall time used for coefficient calculation, in seconds. */
    asig_sample rise_factor; /**< Cached exponential feedback coefficient. */
    asig_sample fall_factor; /**< Cached exponential feedback coefficient. */
    asig_sample minus_two_pi_over_sr; /**< Cached negative two-pi divided by the sampling rate. */
    void (*kernel)(asig_follower2 *self); /**< Cached control-mode processing callback. */
};

/**
 * @brief Initialize an inactive, unregistered envelope processor.
 * @param self Uninitialized storage; owns output on success and is safe to destroy on failure.
 * @param sample_rate Finite positive sampling rate in Hz.
 * @param frames Positive block size in samples.
 * @param input Borrowed initialized stream with at least frames samples, kept alive while connected.
 * @param allocator Copied allocator, or NULL for defaults; its context must outlive the processor.
 * @retval ASIG_OK Initialization succeeded with multiplier 1, offset 0 and cleared envelope history.
 * @retval ASIG_INVALID_ARGUMENT Invalid configuration, input or allocator.
 * @retval ASIG_OUT_OF_MEMORY Output allocation failed.
 */
asig_status asig_follower2_init(
    asig_follower2 *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot a server's effective configuration without registering the stream.
 * @param self Uninitialized processor storage; safe to destroy on failure.
 * @param server Initialized server; subsequent configuration changes do not affect this processor.
 * @param input Borrowed input with at least the effective block size in samples; keep alive while connected.
 * @param allocator Copied allocator or NULL for defaults; its context must outlive the processor.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY, as for the explicit initializer.
 */
asig_status asig_follower2_init_from_server(
    asig_follower2 *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Unregister the stream, free output and clear state; repeated calls are safe.
 * @param self Initialized, zero-initialized or failed-init storage, or NULL. Disconnect consumers first.
 */
void asig_follower2_destroy(asig_follower2 *self);

/**
 * @brief Replace the input without resetting envelope history.
 * @param self Initialized processor.
 * @param input Borrowed stream with at least base.bufsize samples, nonoverlapping with output.
 * @return ASIG_OK on success; ASIG_INVALID_ARGUMENT leaves the previous source unchanged.
 */
asig_status asig_follower2_set_input(asig_follower2 *self, const asig_stream *input);

/**
 * @brief Set scalar risetime and disconnect its audio control without clearing history.
 * @param self Initialized processor.
 * @param value Finite sample-representable risetime in seconds; nonpositive values process as 0.000001.
 * Default is 0.01.
 */
void asig_follower2_set_risetime(asig_follower2 *self, double value);

/**
 * @brief Select an audio control, preserving its stored scalar value and envelope history.
 * @param self Initialized processor.
 * @param source Borrowed stream of at least base.bufsize finite samples, or NULL to restore scalar mode.
 * Keep stream and buffer alive while connected; values use the scalar setter's units and clamping.
 */
void asig_follower2_set_risetime_stream(asig_follower2 *self, const asig_stream *source);

/**
 * @brief Set scalar falltime and disconnect its audio control without clearing history.
 * @param self Initialized processor.
 * @param value Finite sample-representable falltime in seconds; nonpositive values process as 0.000001. Default is 0.1.
 */
void asig_follower2_set_falltime(asig_follower2 *self, double value);

/**
 * @brief Select an audio control, preserving its stored scalar value and envelope history.
 * @param self Initialized processor.
 * @param source Borrowed stream of at least base.bufsize finite samples, or NULL to restore scalar mode.
 * Keep stream and buffer alive while connected; values use the scalar setter's units and clamping.
 */
void asig_follower2_set_falltime_stream(asig_follower2 *self, const asig_stream *source);

/**
 * @brief Process exactly base.bufsize samples and apply the base object's output arithmetic.
 * @param self Initialized processor with valid, live input and control buffers.
 * Processing allocates no memory and ignores stream activity. Configure scheduling and arithmetic through
 * the public asig_object interface using self->base. The output and stream are self->base.data and
 * self->base.stream; their lifetime ends at destruction.
 */
void asig_follower2_process(asig_follower2 *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_FOLLOWER2_H
