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

/** @file binaural.h
 * @brief Native stereo BINAURAL rendering with borrowed audio controls.
 */
#ifndef ASIG_BINAURAL_H
#define ASIG_BINAURAL_H

#include "multi_output.h"
#include "binaural_panner.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Binaural 3D spatialization.
 *
 * Binaural object provides a realtime 3D spatialization over two channels by the mean of combining VBAP
 * and HRTF algorithms.
 *
 * VBAP is used to move the sound over a sixteen channels speaker setup without artifact and its result
 * signals are then processed with Head-related Transfer Functions to mix them on a 3D sphere around a
 * virtual head.
 *
 * This treatment is better perceived when listened with headphones!
 *
 * Binaural generates two output streams per input stream.
 *
 * Keep initialized storage stable; serialize processing, edits and destruction. Providers and dataset owners
 * outlive their connections; the producer outlives all views. Register only base.stream; component indices
 * zero and one are left and right. Stop/play retains history and the most recent component blocks.
 * Controls latch at block start. Virtual-speaker gain smoothing and fixed 128-tap filtering retain history.
 *
 * Owned stereo producer with borrowed input and scalar/audio direction controls.
 */
typedef struct asig_binaural
{
    asig_multi_output base; /**< Owned scheduling, configuration and stereo output. */
    const asig_stream *input; /**< Borrowed readable input. */
    double azi; /**< Scalar control in degrees or normalized span, initially zero. */
    const asig_stream *azi_stream; /**< Optional borrowed audio control. */
    double ele; /**< Scalar control in degrees or normalized span, initially zero. */
    const asig_stream *ele_stream; /**< Optional borrowed audio control. */
    double azispan; /**< Scalar control in degrees or normalized span, initially zero. */
    const asig_stream *azispan_stream; /**< Optional borrowed audio control. */
    double elespan; /**< Scalar control in degrees or normalized span, initially zero. */
    const asig_stream *elespan_stream; /**< Optional borrowed audio control. */
    asig_binaural_panner panner; /**< Owned fixed speaker geometry and smoothing memories. */
    int hrtf_count[16]; /**< Write positions in each virtual speaker ring. */
    asig_sample last_azi; /**< Last block-sampled control value. */
    asig_sample last_ele; /**< Last block-sampled control value. */
    asig_sample last_azispan; /**< Last block-sampled control value. */
    asig_sample last_elespan; /**< Last block-sampled control value. */
    asig_sample hrtf_input_tmp[16][128]; /**< Per-speaker input history. */
    asig_sample hrtf_left_impulses[16][128]; /**< Fixed left-ear impulse coefficients. */
    asig_sample hrtf_right_impulses[16][128]; /**< Fixed right-ear impulse coefficients. */
    asig_sample *vbap_buffer[16]; /**< Per-speaker block workspace. */
    asig_sample *storage; /**< Owned contiguous virtual-speaker workspace. */
} asig_binaural;

/**
 * @brief Initialize an inactive, unregistered stereo producer with silent history.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length, at most INT_MAX/2; allocation products must fit size_t.
 * @param input Borrowed readable stream of at least frames samples; owner outlives connection.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_binaural_init(
    asig_binaural *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registering the producer.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param server Initialized server; later configuration changes do not reconfigure this instance.
 * @param input Borrowed readable stream of at least frames samples; owner outlives connection.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_binaural_init_from_server(
    asig_binaural *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Process one block and update both components without allocating or calling the host.
 * @param self Initialized producer with live providers; serialize processing with all edits.
 */
void asig_binaural_process(asig_binaural *self);

/**
 * @brief Replace the input while retaining filtering, direction and scheduling state.
 * @param self Initialized producer.
 * @param input Borrowed readable stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_binaural_set_input(asig_binaural *self, const asig_stream *input);

/**
 * @brief Unregister and free owned storage; disconnect consumers first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_binaural_destroy(asig_binaural *self);

/**
 * @brief Set a scalar or audio direction control without resetting filtering history.
 * @param self Initialized producer.
 * @param value Azimuth in degrees; ordinary negative values wrap by one turn. Used only for NULL source; nonfinite directions use a bounded fallback during rendering.
 * @param source Optional borrowed readable block of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the scalar and connection.
 */
asig_status asig_binaural_set_azi(asig_binaural *self, double value, const asig_stream *source);

/**
 * @brief Set a scalar or audio direction control without resetting filtering history.
 * @param self Initialized producer.
 * @param value Elevation in degrees, clipped to the supported measurement range. Used only for NULL source; nonfinite directions use a bounded fallback during rendering.
 * @param source Optional borrowed readable block of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the scalar and connection.
 */
asig_status asig_binaural_set_ele(asig_binaural *self, double value, const asig_stream *source);

/**
 * @brief Set a scalar or audio direction control without resetting filtering history.
 * @param self Initialized producer.
 * @param value Horizontal spread fraction, clipped to [0,1]. Used only for NULL source; nonfinite directions use a bounded fallback during rendering.
 * @param source Optional borrowed readable block of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the scalar and connection.
 */
asig_status asig_binaural_set_azispan(asig_binaural *self, double value, const asig_stream *source);

/**
 * @brief Set a scalar or audio direction control without resetting filtering history.
 * @param self Initialized producer.
 * @param value Vertical spread fraction, clipped to [0,1]. Used only for NULL source; nonfinite directions use a bounded fallback during rendering.
 * @param source Optional borrowed readable block of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the scalar and connection.
 */
asig_status asig_binaural_set_elespan(asig_binaural *self, double value, const asig_stream *source);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_BINAURAL_H
