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

/** @file pv_buf_loops.h
 * @brief PVBufLoops native phase-vocoder processor.
 */
#ifndef ASIG_PV_BUF_LOOPS_H
#define ASIG_PV_BUF_LOOPS_H

#include "pv_object.h"
#include "object.h"
#include "table.h"
#include "random.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Phase vocoder buffer with bin independent speed playback.
 *
 * PVBufLoops keeps `length` seconds of pv analysis in memory and gives control on playback position
 * independently for every frequency bin.
 *
 * Do not move initialized storage. Keep all connected providers and their descriptors alive until
 * disconnection; hosts serialize edits and rendering. Processing allocates nothing and invokes no host code.
 * Call prepare_input outside processing when upstream dimensions change. Same-dimension replacement
 * retains history; changed dimensions reset it. Register each scheduling stream once in graph order.
 *
 * PVBufLoops with borrowed sources and owned prepared workspace.
 */
typedef struct asig_pv_buf_loops
{
    asig_pv_object base; /**< Owned output, configuration and scheduler. */
    const asig_pv_stream *input; /**< Borrowed first spectral source. */
    double low; /**< Scalar control before sample conversion. */
    const asig_stream *low_stream; /**< Optional borrowed sample-rate control. */
    double high; /**< Scalar control before sample conversion. */
    const asig_stream *high_stream; /**< Optional borrowed sample-rate control. */
    int size; /**< Prepared FFT length in samples. */
    int olaps; /**< Prepared overlap row count. */
    int hsize; /**< Prepared number of spectral bins (size/2). */
    int hopsize; /**< Prepared hop length in samples. */
    int overcount; /**< Next overlap row to process. */
    int mode; /**< Prepared table scaling or playback distribution mode. */
    asig_sample last_low; /**< Previous low playback-speed endpoint. */
    asig_sample last_high; /**< Previous high playback-speed endpoint. */
    int last_mode; /**< Previous playback distribution selection. */
    asig_sample length; /**< Recording duration in seconds, at sample precision. */
    int num_frames; /**< Prepared number of stored spectral frames. */
    asig_sample one_on_num_frames; /**< Reciprocal prepared frame count. */
    int framecount; /**< Recording or delay ring cursor in spectral frames. */
    asig_sample *speeds; /**< Owned-workspace view of per-bin playback speed ratios. */
    asig_sample *pointers; /**< Owned-workspace views of per-bin normalized or wavetable phase positions. */
    asig_sample **magn_buf; /**< Row views of owned spectral recording/delay magnitude history. */
    asig_sample **freq_buf; /**< Row views of owned spectral recording/delay frequency history in Hz. */
    int update; /**< Nonzero when a control edit requires workspace reset. */
    asig_sample *workspace; /**< Owned contiguous algorithm workspace, or NULL when none is needed. */
    asig_sample **history_rows; /**< Owned pointer rows into recording/delay workspace. */
    uint32_t seed; /**< Owned fallback random state. */
    uint32_t *random_state; /**< Borrowed shared state, or NULL to select seed. */
    void (*process_kernel)(struct asig_pv_buf_loops *self); /**< Cached scalar/audio kernel. */
} asig_pv_buf_loops;

/**
 * @brief Initialize inactive unregistered output and prepare algorithm workspace.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive sample rate in Hz.
 * @param frames Positive block length in samples.
 * @param input Borrowed live PV source with matching effective rate/block size; its owner outlives the connection.
 * @param length Finite positive storage duration in seconds; must round to at least one hop and fit allocation/index limits.
 * @param random_state Optional borrowed RNG state shared with other processors; NULL uses an owned state initialized to one.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_pv_buf_loops_init(
    asig_pv_buf_loops *self,
    double sample_rate,
    int frames,
    const asig_pv_stream *input,
    double length,
    uint32_t *random_state,
    const asig_allocator *allocator
);

/**
 * @brief Initialize with the effective server configuration, without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param server Initialized server whose effective rate and block size are copied.
 * @param input Borrowed live PV source with matching effective rate/block size; its owner outlives the connection.
 * @param length Finite positive storage duration in seconds; must round to at least one hop and fit allocation/index limits.
 * @param random_state Optional borrowed RNG state shared with other processors; NULL uses an owned state initialized to one.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_pv_buf_loops_init_from_server(
    asig_pv_buf_loops *self,
    const asig_server *server,
    const asig_pv_stream *input,
    double length,
    uint32_t *random_state,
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
asig_status asig_pv_buf_loops_prepare_input(asig_pv_buf_loops *self, const asig_pv_stream *input);

/**
 * @brief Process prepared frames without allocation or host calls; malformed/unprepared input suppresses output.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure invalidates the spectral block without freeing workspace.
 */
asig_status asig_pv_buf_loops_process(asig_pv_buf_loops *self);

/**
 * @brief Unregister and release owned output/workspace after downstream consumers disconnect.
 * @param self Initialized, zeroed or destroyed storage; NULL/repeated calls are accepted.
 */
void asig_pv_buf_loops_destroy(asig_pv_buf_loops *self);

/**
 * @brief Select scalar or audio control without resetting history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param value Low endpoint of per-bin playback speed ratio. Scalar used only when source is NULL; must be finite.
 * @param source Optional borrowed compatible audio control, sampled at hop-ending offsets; keep its owner alive.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_pv_buf_loops_set_low(asig_pv_buf_loops *self, double value, const asig_stream *source);

/**
 * @brief Select scalar or audio control without resetting history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param value High endpoint of per-bin playback speed ratio. Scalar used only when source is NULL; must be finite.
 * @param source Optional borrowed compatible audio control, sampled at hop-ending offsets; keep its owner alive.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_pv_buf_loops_set_high(asig_pv_buf_loops *self, double value, const asig_stream *source);

/**
 * @brief Select the algorithm variant without reallocating.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param value Gate: zero normal, nonzero inverse. Table effects: zero direct, nonzero scaled. Loops: distribution 0–6, otherwise linear.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_pv_buf_loops_set_mode(asig_pv_buf_loops *self, int value);

/**
 * @brief Zero per-bin playback/modulation pointers without clearing recorded frames.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 */
void asig_pv_buf_loops_reset(asig_pv_buf_loops *self);

/**
 * @brief Begin recording again; loop variants also reset playback pointers.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 */
void asig_pv_buf_loops_rewind(asig_pv_buf_loops *self);

/**
 * @brief Select a borrowed shared RNG or restore the owned fallback state.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param state Shared state kept alive while connected; NULL selects self-owned state. Does not reseed or refill existing values.
 */
void asig_pv_buf_loops_set_random_state(asig_pv_buf_loops *self, uint32_t *state);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_PV_BUF_LOOPS_H
