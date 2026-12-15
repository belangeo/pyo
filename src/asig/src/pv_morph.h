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

/** @file pv_morph.h
 * @brief PVMorph native phase-vocoder processor.
 */
#ifndef ASIG_PV_MORPH_H
#define ASIG_PV_MORPH_H

#include "pv_object.h"
#include "object.h"
#include "table.h"
#include "random.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Performs spectral morphing between two phase vocoder streaming object.
 *
 * According to `fade` argument, the amplitudes from `input` and `input2` are interpolated linearly while
 * the frequencies are interpolated exponentially.
 *
 * Do not move initialized storage. Keep all connected providers and their descriptors alive until
 * disconnection; hosts serialize edits and rendering. Processing allocates nothing and invokes no host code.
 * Call prepare_input outside processing when upstream dimensions change. Same-dimension replacement
 * retains history; changed dimensions reset it. Register each scheduling stream once in graph order.
 *
 * PVMorph with borrowed sources and owned prepared workspace.
 */
typedef struct asig_pv_morph
{
    asig_pv_object base; /**< Owned output, configuration and scheduler. */
    const asig_pv_stream *input; /**< Borrowed first spectral source. */
    const asig_pv_stream *input2; /**< Borrowed matching second spectral source. */
    double fade; /**< Scalar control before sample conversion. */
    const asig_stream *fade_stream; /**< Optional borrowed sample-rate control. */
    int size; /**< Prepared FFT length in samples. */
    int olaps; /**< Prepared overlap row count. */
    int hsize; /**< Prepared number of spectral bins (size/2). */
    int hopsize; /**< Prepared hop length in samples. */
    int overcount; /**< Next overlap row to process. */
    int update; /**< Nonzero when a control edit requires workspace reset. */
    asig_sample *workspace; /**< Owned contiguous algorithm workspace, or NULL when none is needed. */
    void (*process_kernel)(struct asig_pv_morph *self); /**< Cached scalar/audio kernel. */
} asig_pv_morph;

/**
 * @brief Initialize inactive unregistered output and prepare algorithm workspace.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive sample rate in Hz.
 * @param frames Positive block length in samples.
 * @param input Borrowed live PV source with matching effective rate/block size; its owner outlives the connection.
 * @param input2 Borrowed live second source with the same rate/block/FFT/overlap dimensions as input.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_pv_morph_init(
    asig_pv_morph *self,
    double sample_rate,
    int frames,
    const asig_pv_stream *input,
    const asig_pv_stream *input2,
    const asig_allocator *allocator
);

/**
 * @brief Initialize with the effective server configuration, without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param server Initialized server whose effective rate and block size are copied.
 * @param input Borrowed live PV source with matching effective rate/block size; its owner outlives the connection.
 * @param input2 Borrowed live second source with the same rate/block/FFT/overlap dimensions as input.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_pv_morph_init_from_server(
    asig_pv_morph *self,
    const asig_server *server,
    const asig_pv_stream *input,
    const asig_pv_stream *input2,
    const asig_allocator *allocator
);

/**
 * @brief Prepare changed dimensions outside rendering; same dimensions preserve history unless a reset is pending.
 * Allocation failure preserves owned buffers. Failure while following the currently connected source
 * suppresses its output block; explicit replacement with an invalid new source preserves the connection.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param input Borrowed live PV source with matching effective rate/block size; its owner outlives the connection.
 * @param input2 Borrowed live second source with the same rate/block/FFT/overlap dimensions as input.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure preserves owned allocations and follows the invalidity rule above.
 */
asig_status asig_pv_morph_prepare_input(
    asig_pv_morph *self,
    const asig_pv_stream *input,
    const asig_pv_stream *input2
);

/**
 * @brief Process prepared frames without allocation or host calls; malformed/unprepared input suppresses output.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure invalidates the spectral block without freeing workspace.
 */
asig_status asig_pv_morph_process(asig_pv_morph *self);

/**
 * @brief Unregister and release owned output/workspace after downstream consumers disconnect.
 * @param self Initialized, zeroed or destroyed storage; NULL/repeated calls are accepted.
 */
void asig_pv_morph_destroy(asig_pv_morph *self);

/**
 * @brief Select scalar or audio control without resetting history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param value Crossfade/morph factor. Scalar used only when source is NULL; must be finite.
 * @param source Optional borrowed compatible audio control, sampled at hop-ending offsets; keep its owner alive.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_pv_morph_set_fade(asig_pv_morph *self, double value, const asig_stream *source);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_PV_MORPH_H
