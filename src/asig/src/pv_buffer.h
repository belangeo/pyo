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

/** @file pv_buffer.h
 * @brief PVBuffer native phase-vocoder processor.
 */
#ifndef ASIG_PV_BUFFER_H
#define ASIG_PV_BUFFER_H

#include "pv_object.h"
#include "object.h"
#include "table.h"
#include "random.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Phase vocoder buffer and playback with transposition.
 *
 * PVBuffer keeps `length` seconds of pv analysis in memory and gives control on playback position and
 * transposition.
 *
 * Do not move initialized storage. Keep all connected providers and their descriptors alive until
 * disconnection; hosts serialize edits and rendering. Processing allocates nothing and invokes no host code.
 * Call prepare_input outside processing when upstream dimensions change. Same-dimension replacement
 * retains history; changed dimensions reset it. Register each scheduling stream once in graph order.
 *
 * PVBuffer with borrowed sources and owned prepared workspace.
 */
typedef struct asig_pv_buffer
{
    asig_pv_object base; /**< Owned output, configuration and scheduler. */
    const asig_pv_stream *input; /**< Borrowed first spectral source. */
    double pitch; /**< Scalar control before sample conversion. */
    const asig_stream *pitch_stream; /**< Optional borrowed sample-rate control. */
    const asig_stream *index_stream; /**< Borrowed normalized playback index. */
    int size; /**< Prepared FFT length in samples. */
    int olaps; /**< Prepared overlap row count. */
    int hsize; /**< Prepared number of spectral bins (size/2). */
    int hopsize; /**< Prepared hop length in samples. */
    int overcount; /**< Next overlap row to process. */
    asig_sample length; /**< Recording duration in seconds, at sample precision. */
    int num_frames; /**< Prepared number of stored spectral frames. */
    int framecount; /**< Recording or delay ring cursor in spectral frames. */
    asig_sample **magn_buf; /**< Row views of owned spectral recording/delay magnitude history. */
    asig_sample **freq_buf; /**< Row views of owned spectral recording/delay frequency history in Hz. */
    int update; /**< Nonzero when a control edit requires workspace reset. */
    asig_sample *workspace; /**< Owned contiguous algorithm workspace, or NULL when none is needed. */
    asig_sample **history_rows; /**< Owned pointer rows into recording/delay workspace. */
    void (*process_kernel)(struct asig_pv_buffer *self); /**< Cached scalar/audio kernel. */
} asig_pv_buffer;

/**
 * @brief Initialize inactive unregistered output and prepare algorithm workspace.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive sample rate in Hz.
 * @param frames Positive block length in samples.
 * @param input Borrowed live PV source with matching effective rate/block size; its owner outlives the connection.
 * @param index Borrowed compatible audio playback index, clipped to [0,1]; one selects the last frame.
 * @param length Finite positive storage duration in seconds; must round to at least one hop and fit allocation/index limits.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_pv_buffer_init(
    asig_pv_buffer *self,
    double sample_rate,
    int frames,
    const asig_pv_stream *input,
    const asig_stream *index,
    double length,
    const asig_allocator *allocator
);

/**
 * @brief Initialize with the effective server configuration, without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param server Initialized server whose effective rate and block size are copied.
 * @param input Borrowed live PV source with matching effective rate/block size; its owner outlives the connection.
 * @param index Borrowed compatible audio playback index, clipped to [0,1]; one selects the last frame.
 * @param length Finite positive storage duration in seconds; must round to at least one hop and fit allocation/index limits.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_pv_buffer_init_from_server(
    asig_pv_buffer *self,
    const asig_server *server,
    const asig_pv_stream *input,
    const asig_stream *index,
    double length,
    const asig_allocator *allocator
);

/**
 * @brief Prepare changed dimensions outside rendering; same dimensions preserve history unless a reset is pending.
 * Allocation failure preserves owned buffers. Failure while following the currently connected source
 * suppresses its output block; explicit replacement with an invalid new source preserves the connection.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param input Borrowed live PV source with matching effective rate/block size; its owner outlives the connection.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure preserves owned allocations and follows the invalidity rule above.
 */
asig_status asig_pv_buffer_prepare_input(asig_pv_buffer *self, const asig_pv_stream *input);

/**
 * @brief Process prepared frames without allocation or host calls; malformed/unprepared input suppresses output.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure invalidates the spectral block without freeing workspace.
 */
asig_status asig_pv_buffer_process(asig_pv_buffer *self);

/**
 * @brief Unregister and release owned output/workspace after downstream consumers disconnect.
 * @param self Initialized, zeroed or destroyed storage; NULL/repeated calls are accepted.
 */
void asig_pv_buffer_destroy(asig_pv_buffer *self);

/**
 * @brief Select scalar or audio control without resetting history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param value Frequency multiplier; nonnegative for remapping. Scalar used only when source is NULL; must be finite.
 * @param source Optional borrowed compatible audio control, sampled at hop-ending offsets; keep its owner alive.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_pv_buffer_set_pitch(asig_pv_buffer *self, double value, const asig_stream *source);

/**
 * @brief Replace the borrowed audio playback index without resetting recording history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param source Compatible borrowed audio stream; keep its owner alive until disconnected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_pv_buffer_set_index(asig_pv_buffer *self, const asig_stream *source);

/**
 * @brief Replace recording storage and clear its history transactionally.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param value Finite positive seconds, rounding to at least one hop; failure preserves the previous length and buffers.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve existing state.
 */
asig_status asig_pv_buffer_set_length(asig_pv_buffer *self, double value);

/**
 * @brief Begin recording again; loop variants also reset playback pointers.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 */
void asig_pv_buffer_rewind(asig_pv_buffer *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_PV_BUFFER_H
