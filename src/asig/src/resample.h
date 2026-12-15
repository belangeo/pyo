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

/** @file resample.h
 * @brief Native Resample processing.
 */
#ifndef ASIG_RESAMPLE_H
#define ASIG_RESAMPLE_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Realtime upsampling or downsampling of an audio signal.
 *
 * Bridges signals between different sample rates. When constructing a graph with server resampling
 * blocks, create a resampler at each rate boundary. The server-based initializer selects its fixed
 * ratio and direction from the current and previous resampling factors. A negative server factor
 * gives an effective rate of current_rate / abs(factor); a positive factor gives current_rate * factor.
 * The mode selects the interpolation/decimation method. See asig_server_begin_resampling() and
 * asig_server_end_resampling().
 *
 * Initialization fixes the integer ratio and direction. Modes zero and one pad/hold on upsampling and discard on
 * downsampling; filtered modes use the specified taps per phase and existing histories before accepting new input.
 * Successful mode edits clear histories and normalize the write position; failed edits preserve all state.
 * Rendering never allocates.
 * Initialize before use, retain connected providers, and serialize edits with rendering.
 *
 * Owns Resample processing state and buffers.
 */
typedef struct asig_resample
{
    asig_object base; /**< Owned scheduling, arithmetic and output storage. */
    const asig_stream *input_stream; /**< Borrowed input; provider must outlive its connection. */
    asig_sample **pimpulse; /**< Coefficient row aliases into owned rows/workspace. */
    asig_sample **pinput; /**< History row aliases into owned rows/workspace. */
    int factor; /**< Positive integer conversion factor, fixed at initialization. */
    int count; /**< Circular history write position; normalized when reducing the filter length. */
    int dir; /**< Fixed conversion direction: zero downsamples, one upsamples. */
    int size; /**< Total coefficient count, factor times the selected mode. */
    asig_sample **rows; /**< Owned coefficient/history pointer rows. */
    asig_sample *workspace; /**< Owned contiguous coefficient/history samples. */
    int input_frames; /**< Required input samples per output block. */
    void (*process)(struct asig_resample *self); /**< Cached numerical kernel. */
} asig_resample;

/**
 * @brief Initialize an inactive, unregistered utility processor.
 * Connect required providers before processing. Hosts serialize rendering and edits.
 * @param self Uninitialized or destroyed object; failure is safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive output processing rate in Hz.
 * @param frames Positive fixed output block length in samples.
 * @param factor Positive integer conversion factor; upsampling requires frames to be divisible by it.
 * @param direction Zero downsamples, one upsamples; required input size is frames*factor or frames/factor.
 * @param mode Zero pads/discards, one holds/discards, two or greater uses that many taps per polyphase row.
 * @param allocator Copied allocator or NULL for default; may point inside self. Keep context alive until
 * destruction.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_resample_init(
    asig_resample *self,
    double sample_rate,
    int frames,
    int factor,
    int direction,
    int mode,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registering the stream.
 * @param self Uninitialized or destroyed object; failed initialization is safe to destroy.
 * @param server Initialized borrowed server; effective rate/block length and previous/current resampling factors
 * are copied.
 * @param mode Nonnegative conversion mode, in taps per phase for filtered modes.
 * @param allocator Copied callbacks or NULL for default; context remains host-owned and must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_resample_init_from_server(
    asig_resample *self,
    const asig_server *server,
    int mode,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release owned buffers, leaving borrowed providers untouched.
 * @param self Initialized, zero-initialized or destroyed object; NULL is accepted.
 */
void asig_resample_destroy(asig_resample *self);

/**
 * @brief Process the configured output block without allocating.
 * Uses cached numerical and output-arithmetic dispatch; no host callbacks are invoked.
 * @param self Initialized processor with live compatible providers; serialize access with edits.
 */
void asig_resample_process(asig_resample *self);

/**
 * @brief Replace the input control or connection without resetting history.
 * @param self Initialized processor with serialized access.
 * @param value Ignored for a required stream.
 * @param source Required borrowed stream of at least input_frames samples; retain its provider until replaced.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the current configuration.
 */
asig_status asig_resample_set_input(asig_resample *self, double value, const asig_stream *source);

/**
 * @brief Prepare replacement filter storage atomically outside rendering.
 * @param self Initialized processor; serialize edits against all readers/rendering.
 * @param mode Nonnegative mode; two or greater specifies taps per phase. Old filter histories are cleared on
 * successful replacement.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure preserves all prior storage and history.
 */
asig_status asig_resample_set_mode(asig_resample *self, int mode);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_RESAMPLE_H
