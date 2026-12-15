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

/** @file vocoder.h
 * @brief Vocoder native filtering and persistent history.
 */
#ifndef ASIG_VOCODER_H
#define ASIG_VOCODER_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Applies the spectral envelope of a first sound to the spectrum of a second sound.
 *
 * The vocoder is an analysis/synthesis system, historically used to reproduce human speech. In the
 * encoder, the first input (spectral envelope) is passed through a multiband filter, each band is passed
 * through an envelope follower, and the control signals from the envelope followers are communicated to
 * the decoder. The decoder applies these (amplitude) control signals to corresponding filters modifying
 * the second source (exciter).
 *
 * Input supplies the spectral envelope and input2 the excitation. Each band owns recursive analysis/synthesis
 * and follower history.
 * Initialize before use, keep storage at a stable address, and serialize all access.
 * Borrowed source owners must remain alive until disconnected. Use base for scheduling and arithmetic.
 *
 * Owned Vocoder state with borrowed sources and cached dispatch.
 */
typedef struct asig_vocoder
{
    asig_object base; /**< Owned output, arithmetic, stream and fixed configuration. */
    void (*process)(struct asig_vocoder *self); /**< Cached processing kernel. */
    const asig_stream *input; /**< Borrowed readable audio source; owner outlives connection. */
    const asig_stream *input2; /**< Borrowed readable audio source; owner outlives connection. */
    double freq; /**< Frequency in Hz; scalar default 60. */
    const asig_stream *freq_stream; /**< Optional borrowed control source. */
    double spread; /**< Frequency expansion factor; scalar default 1.25. */
    const asig_stream *spread_stream; /**< Optional borrowed control source. */
    double q; /**< Resonance/Q factor; scalar default 20. */
    const asig_stream *q_stream; /**< Optional borrowed control source. */
    double slope; /**< Envelope follower slope; scalar default 0.5. */
    const asig_stream *slope_stream; /**< Optional borrowed control source. */
    asig_sample last_freq; /**< Persistent filter state. */
    asig_sample last_spread; /**< Persistent filter state. */
    asig_sample last_q; /**< Persistent filter state. */
    asig_sample last_slope; /**< Persistent filter state. */
    asig_sample factor; /**< Persistent filter state. */
    int stages; /**< Persistent filter state. */
    int last_stages; /**< Persistent filter state. */
    int flag; /**< Persistent filter state. */
    asig_sample nyquist; /**< Persistent filter state. */
    asig_sample two_pi_on_sr; /**< Persistent filter state. */
    asig_sample *y1; /**< Owned workspace. */
    asig_sample *y2; /**< Owned workspace. */
    asig_sample *yy1; /**< Owned workspace. */
    asig_sample *yy2; /**< Owned workspace. */
    asig_sample *follow; /**< Owned workspace. */
    asig_sample *b0; /**< Owned workspace. */
    asig_sample *b2; /**< Owned workspace. */
    asig_sample *a0; /**< Owned workspace. */
    asig_sample *a1; /**< Owned workspace. */
    asig_sample *a2; /**< Owned workspace. */
    asig_sample *storage; /**< Owned contiguous workspace allocation. */
} asig_vocoder;

/**
 * @brief Initialize an inactive, unregistered Vocoder with zero history and unit output arithmetic.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive rate in Hz.
 * @param frames Positive block size in samples.
 * @param input Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param input2 Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param stages Positive cascade/band count; allocation products and doubled indices must fit native limits.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_vocoder_init(
    asig_vocoder *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_stream *input2,
    int stages,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registering a stream.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param server Initialized server; later configuration changes do not reconfigure this object.
 * @param input Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param input2 Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param stages Positive cascade/band count; allocation products and doubled indices must fit native limits.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_vocoder_init_from_server(
    asig_vocoder *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_stream *input2,
    int stages,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and free owned storage; disconnect consumers first.
 * @param self Initialized, zeroed, or destroyed storage; NULL is accepted.
 */
void asig_vocoder_destroy(asig_vocoder *self);

/**
 * @brief Process one block and apply cached output arithmetic without allocation.
 * @param self Initialized processor with live borrowed sources; serialize processing and edits.
 */
void asig_vocoder_process(asig_vocoder *self);

/**
 * @brief Replace the borrowed input connection without resetting history.
 * @param self Initialized processor.
 * @param input Readable stream of at least base.bufsize samples; owner must outlive the connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_vocoder_set_input(asig_vocoder *self, const asig_stream *input);

/**
 * @brief Replace the borrowed input2 connection without resetting history.
 * @param self Initialized processor.
 * @param input2 Readable stream of at least base.bufsize samples; owner must outlive the connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_vocoder_set_input2(asig_vocoder *self, const asig_stream *input2);

/**
 * @brief Set a scalar or borrowed audio control without resetting history.
 * @param self Initialized processor.
 * @param value Frequency in Hz. Used when source is NULL; processing retains the filter equations and clamps.
 * @param source Optional readable stream of at least base.bufsize samples; owner outlives the connection. Audio values are read for every sample.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_vocoder_set_freq(asig_vocoder *self, double value, const asig_stream *source);

/**
 * @brief Set a scalar or borrowed audio control without resetting history.
 * @param self Initialized processor.
 * @param value Frequency expansion factor. Used when source is NULL; processing retains the filter equations and clamps.
 * @param source Optional readable stream of at least base.bufsize samples; owner outlives the connection. Audio values are read for every sample.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_vocoder_set_spread(asig_vocoder *self, double value, const asig_stream *source);

/**
 * @brief Set a scalar or borrowed audio control without resetting history.
 * @param self Initialized processor.
 * @param value Resonance/Q factor. Used when source is NULL; processing retains the filter equations and clamps.
 * @param source Optional readable stream of at least base.bufsize samples; owner outlives the connection. Audio values are read for every sample.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_vocoder_set_q(asig_vocoder *self, double value, const asig_stream *source);

/**
 * @brief Set a scalar or borrowed audio control without resetting history.
 * @param self Initialized processor.
 * @param value Envelope follower slope. Used when source is NULL; processing retains the filter equations and clamps.
 * @param source Optional readable stream of at least base.bufsize samples; owner outlives the connection. Sample zero is used per block.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_vocoder_set_slope(asig_vocoder *self, double value, const asig_stream *source);

/**
 * @brief Replace workspace atomically and reset history using the current controls.
 * @param self Initialized processor.
 * @param stages Positive stages; checked allocation products and indices must fit native limits.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure preserves all state.
 */
asig_status asig_vocoder_set_stages(asig_vocoder *self, int stages);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_VOCODER_H
