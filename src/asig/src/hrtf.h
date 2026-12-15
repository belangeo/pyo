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

/** @file hrtf.h
 * @brief Native stereo HRTF rendering with borrowed audio controls.
 */
#ifndef ASIG_HRTF_H
#define ASIG_HRTF_H

#include "multi_output.h"
#include "hrtf_data.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Head-Related Transfer Function 3D spatialization.
 *
 * HRTF describes how a given sound wave input is filtered by the diffraction and reflection properties
 * of the head, pinna, and torso, before the sound reaches the transduction machinery of the eardrum and
 * inner ear.
 *
 * This object takes a source signal and spatialises it in the 3D space around a listener by convolving
 * the source with stored Head Related Impulse Response (HRIR) based filters. This works under ideal
 * listening context, ie. when listening with headphones.
 *
 * HRTF generates two output streams per input stream.
 *
 * Keep initialized storage stable; serialize processing, edits and destruction. Providers and dataset owners
 * outlive their connections; the producer outlives all views. Register only base.stream; component indices
 * zero and one are left and right. Stop/play retains history and the most recent component blocks.
 * Direction controls latch every impulse-length samples, with smoothing and impulse crossfading.
 *
 * Owned stereo producer with borrowed input and scalar/audio direction controls.
 */
typedef struct asig_hrtf
{
    asig_multi_output base; /**< Owned scheduling, configuration and stereo output. */
    const asig_stream *input; /**< Borrowed readable input. */
    double azi; /**< Scalar control in degrees or normalized span, initially zero. */
    const asig_stream *azi_stream; /**< Optional borrowed audio control. */
    double ele; /**< Scalar control in degrees or normalized span, initially zero. */
    const asig_stream *ele_stream; /**< Optional borrowed audio control. */
    const asig_hrtf_data *data; /**< Borrowed immutable dataset; owner outlives connection. */
    int length; /**< Fixed impulse length in samples. */
    int hrtf_count; /**< Input ring position. */
    int hrtf_sample_count; /**< Position within impulse crossfade. */
    asig_sample hrtf_last_azi; /**< Smoothed azimuth in degrees. */
    asig_sample hrtf_last_ele; /**< Smoothed elevation in degrees. */
    asig_sample *hrtf_input_tmp; /**< Input ring inside owned workspace. */
    asig_sample *current_impulses[2]; /**< Current stereo impulse pair. */
    asig_sample *previous_impulses[2]; /**< Previous stereo impulse pair. */
    asig_sample *twiddle[4]; /**< Prepared inverse FFT tables. */
    asig_sample *scratch; /**< Owned inverse-transform workspace. */
    asig_sample *storage; /**< Owned contiguous ring/impulse/transform allocation. */
} asig_hrtf;

/**
 * @brief Initialize an inactive, unregistered stereo producer with silent history.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length, at most INT_MAX/2; allocation products must fit size_t.
 * @param input Borrowed readable stream of at least frames samples; owner outlives connection.
 * @param data Borrowed initialized immutable dataset; keep alive until this producer is destroyed.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_hrtf_init(
    asig_hrtf *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_hrtf_data *data,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registering the producer.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; later configuration changes do not reconfigure this instance.
 * @param input Borrowed readable stream of at least frames samples; owner outlives connection.
 * @param data Borrowed initialized immutable dataset; keep alive until this producer is destroyed.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_hrtf_init_from_server(
    asig_hrtf *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_hrtf_data *data,
    const asig_allocator *allocator
);

/**
 * @brief Process one block and update both components without allocating or calling the host.
 * @param self Initialized producer with live providers; serialize processing with all edits.
 */
void asig_hrtf_process(asig_hrtf *self);

/**
 * @brief Replace the input while retaining filtering, direction and scheduling state.
 * @param self Initialized producer.
 * @param input Borrowed readable stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_hrtf_set_input(asig_hrtf *self, const asig_stream *input);

/**
 * @brief Unregister and free owned storage; disconnect consumers first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_hrtf_destroy(asig_hrtf *self);

/**
 * @brief Set a scalar or audio direction control without resetting filtering history.
 * @param self Initialized producer.
 * @param value Azimuth in degrees; ordinary negative values wrap by one turn. Used only for NULL source; nonfinite directions use a bounded fallback during rendering.
 * @param source Optional borrowed readable block of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the scalar and connection.
 */
asig_status asig_hrtf_set_azi(asig_hrtf *self, double value, const asig_stream *source);

/**
 * @brief Set a scalar or audio direction control without resetting filtering history.
 * @param self Initialized producer.
 * @param value Elevation in degrees, clipped to the supported measurement range. Used only for NULL source; nonfinite directions use a bounded fallback during rendering.
 * @param source Optional borrowed readable block of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the scalar and connection.
 */
asig_status asig_hrtf_set_ele(asig_hrtf *self, double value, const asig_stream *source);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_HRTF_H
