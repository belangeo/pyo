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

/** @file frame_delta.h
 * @brief Native frame delta processing.
 */
#ifndef ASIG_FRAME_DELTA_H
#define ASIG_FRAME_DELTA_H

#include "multi_output.h"
#include "fft_kernel.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Computes the phase differences between successive frames.
 *
 * The difference between the phase values of successive FFT frames for a given bin determines the exact
 * frequency of the energy centered in that bin. This is often known as the phase difference (and
 * sometimes also referred to as phase derivative or instantaneous frequency if it's been subjected to a
 * few additional calculations).
 *
 * In order to reconstruct a plausible playback of re-ordered FFT frames, we need to calculate the phase
 * difference between successive frames and use it to construct a `running phase` (by simply summing the
 * successive differences with FrameAccum) for the output FFT frames.
 *
 * Borrowed sources must outlive connections. Initialize before use; disconnect consumers before destruction.
 *
 * Owned frame delta state. Keep at a stable address; serialize processing and edits.
 */
typedef struct
{
    asig_multi_output base; /**< Scheduling and stable overlap outputs. */
    const asig_stream **inputs; /**< Owned array of borrowed sources, one per overlap. */
    asig_sample *input_buffer; /**< Owned input snapshot preserving feedback block semantics. */
    asig_sample *history; /**< Owned overlap-major phase or magnitude history. */
    int frame_size; /**< Frame length in samples. */
    int overlaps; /**< Fixed number of overlap channels. */
    int hopsize; /**< Frame length divided by overlap count. */
    int count; /**< Next frame sample index. */
} asig_frame_delta;

/**
 * @brief Initialize an inactive producer without registration.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive rate in Hz.
 * @param frames Positive block size in samples.
 * @param inputs Array of overlaps readable streams, copied; owners outlive connections.
 * @param frame_size Power of two, at least 2 samples and at least overlaps.
 * @param overlaps Positive fixed number of input/output channels.
 * @param allocator Callbacks to copy, or NULL for standard allocation.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_frame_delta_init(
    asig_frame_delta *self,
    double sample_rate,
    int frames,
    const asig_stream *const *inputs,
    int frame_size,
    int overlaps,
    const asig_allocator *allocator
);

/**
 * @brief Reset frame history atomically; output descriptors remain stable.
 * @param self Initialized producer.
 * @param frame_size Power of two, at least 2 samples and at least overlaps.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure preserves state.
 */
asig_status asig_frame_delta_set_frame_size(asig_frame_delta *self, int frame_size);

/**
 * @brief Replace all input connections atomically.
 * @param self Initialized producer.
 * @param inputs Array of overlaps readable streams, copied; owners outlive connections.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves connections.
 */
asig_status asig_frame_delta_set_inputs(asig_frame_delta *self, const asig_stream *const *inputs);

/**
 * @brief Compute all overlaps once without allocation.
 * @param self Initialized producer with live sources; phase inputs are finite radians.
 */
void asig_frame_delta_process(asig_frame_delta *self);

/**
 * @brief Unregister and free owned storage.
 * @param self Initialized, zeroed, or destroyed storage; NULL is accepted.
 */
void asig_frame_delta_destroy(asig_frame_delta *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_FRAME_DELTA_H
