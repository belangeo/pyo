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

/** @file band_splitter.h
 * @brief Logarithmically spaced second-order bandpass analysis and raw band outputs.
 */

#ifndef ASIG_BAND_SPLITTER_H
#define ASIG_BAND_SPLITTER_H

#include "multi_output.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief One bandpass producer owning filter memories and stable raw band descriptors.
 * Register base.stream once; each raw band can feed independently scheduled asig_output views.
 * Keep initialized state at a stable address and all borrowed input/control streams alive while connected.
 * Serialize all processing and mutation. Stop/duration affect producer scheduling; previously generated
 * raw samples remain available until the next process call or destruction.
 */
typedef struct asig_band_splitter asig_band_splitter;

/**
 * @brief Splits an input signal into multiple frequency bands.
 *
 * The input signal will be separated into `num` bands between `min` and `max` frequencies using
 * second-order bandpass filters. Each band will then be assigned to an independent audio stream. Useful
 * for multiband processing.
 *
 * Public producer state; controls and connections must be changed through the setters.
 */
struct asig_band_splitter
{
    asig_multi_output base; /**< Owned producer stream, raw descriptors and contiguous band samples. */
    const asig_stream *input; /**< Borrowed input with at least base.bufsize samples. */
    double q; /**< Stored scalar quality factor, initially 1. */
    const asig_stream *q_stream; /**< Borrowed per-sample quality factor, or NULL for scalar mode. */
    int bands; /**< Fixed positive number of bandpass filters. */
    asig_sample min_freq; /**< Sample-precision first frequency endpoint in Hz. */
    asig_sample max_freq; /**< Sample-precision geometric upper endpoint in Hz, excluded from the bands. */
    int init; /**< Nonzero until the first processing call primes every memory from input sample zero. */
    asig_sample half_sr; /**< Cached upper frequency clamp: sample rate divided by 2.01. */
    asig_sample two_pi_on_sr; /**< Cached sample-precision angular-frequency conversion. */
    asig_sample *storage; /**< Owned workspace containing ten bands-length arrays. */
    asig_sample *band_freqs; /**< Geometrically spaced center frequencies before processing-time clamping. */
    asig_sample *x1; /**< Per-band previous input memory borrowed from storage. */
    asig_sample *x2; /**< Per-band second previous input memory borrowed from storage. */
    asig_sample *y1; /**< Per-band previous output memory borrowed from storage. */
    asig_sample *y2; /**< Per-band second previous output memory borrowed from storage. */
    asig_sample *b0; /**< Per-band b0 coefficients borrowed from storage. */
    asig_sample *b2; /**< Per-band b2 coefficients borrowed from storage. */
    asig_sample *a0; /**< Per-band a0 coefficients borrowed from storage. */
    asig_sample *a1; /**< Per-band a1 coefficients borrowed from storage. */
    asig_sample *a2; /**< Per-band a2 coefficients borrowed from storage. */
    void (*kernel)(asig_band_splitter *self); /**< Cached scalar/audio processing callback. */
};

/**
 * @brief Allocate an inactive, unregistered bandpass producer with cleared outputs and Q 1 coefficients.
 * @param self Uninitialized storage; destroy before reinitializing. Failure leaves storage safe to destroy.
 * @param sample_rate Finite positive rate in Hz yielding finite positive sample-precision conversion factors.
 * @param frames Positive processing block size in samples.
 * @param input Borrowed initialized input containing at least frames samples; keep alive while connected.
 * @param bands Positive band count; descriptor, sample and workspace allocation products must fit size_t.
 * @param min_freq Finite positive first center frequency in Hz, representable in sample precision.
 * @param max_freq Finite positive geometric endpoint in Hz, representable in sample precision.
 * Equal or descending endpoints are supported. Centers use exponent band / bands; the final endpoint is
 * excluded. Processing clamps centers at 1 Hz and sample_rate / 2.01 in the established branch order.
 * @param allocator Copied callbacks or NULL for defaults; its context must outlive this producer.
 * @retval ASIG_OK All storage was prepared; first processing primes histories from the first input sample.
 * @retval ASIG_INVALID_ARGUMENT Invalid storage, dimensions, input, allocator or numerical configuration.
 * @retval ASIG_OUT_OF_MEMORY An allocation failed; all partially allocated storage has been released.
 */
asig_status asig_band_splitter_init(
    asig_band_splitter *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int bands,
    double min_freq,
    double max_freq,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot a server's effective configuration without registering the producer.
 * @param self Uninitialized storage, safe to destroy on failure; destroy before reinitializing.
 * @param server Initialized server; later configuration changes do not reconfigure this producer.
 * @param input Borrowed input with at least the effective block size in samples; keep alive while connected.
 * @param bands Positive number of bands with representable storage dimensions.
 * @param min_freq Finite positive first center frequency in Hz, representable in sample precision.
 * @param max_freq Finite positive geometric endpoint in Hz, representable in sample precision.
 * @param allocator Copied allocator or NULL for defaults; its context must outlive this producer.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY, as for the explicit initializer.
 */
asig_status asig_band_splitter_init_from_server(
    asig_band_splitter *self,
    const asig_server *server,
    const asig_stream *input,
    int bands,
    double min_freq,
    double max_freq,
    const asig_allocator *allocator
);

/**
 * @brief Unregister, release owned storage and clear state; repeated calls are safe.
 * @param self Initialized, zero-initialized or failed-initialization storage, or NULL.
 * Disconnect all output consumers first. Borrowed input/control sources remain owned by the caller.
 */
void asig_band_splitter_destroy(asig_band_splitter *self);

/**
 * @brief Replace the borrowed input without resetting filter history or current raw output.
 * @param self Initialized producer.
 * @param input Borrowed initialized stream with at least base.bufsize samples, nonoverlapping with raw outputs.
 * Keep its descriptor and data alive while connected.
 * @return ASIG_OK on replacement; ASIG_INVALID_ARGUMENT preserves the previous connection.
 */
asig_status asig_band_splitter_set_input(asig_band_splitter *self, const asig_stream *input);

/**
 * @brief Store a scalar quality factor and select scalar processing without resetting filter history.
 * @param self Initialized producer.
 * @param value Stored dimensionless Q, normally [1, 500]. Any double, including NaN and infinity, is accepted.
 * Scalar selection retains the currently prepared coefficients; initial coefficients use Q 1, and changing
 * from audio Q retains the coefficients prepared by the last processed audio sample.
 * @return ASIG_OK on success; ASIG_INVALID_ARGUMENT for invalid storage preserves the existing state.
 */
asig_status asig_band_splitter_set_q(asig_band_splitter *self, double value);

/**
 * @brief Select borrowed per-sample Q, preserving scalar value and filter history.
 * @param self Initialized producer.
 * @param source Initialized stream with at least base.bufsize Q samples, or NULL to restore scalar mode.
 * Keep its descriptor and data alive while connected. Samples follow the original filter equations,
 * including zero, negative, infinite and NaN Q; these may produce unstable or nonfinite outputs and history.
 * No Q clamping or nonfinite recovery is applied.
 * @return ASIG_OK on success; ASIG_INVALID_ARGUMENT preserves the previous source and mode.
 */
asig_status asig_band_splitter_set_q_stream(asig_band_splitter *self, const asig_stream *source);

/**
 * @brief Generate every raw band block once without allocation or output arithmetic.
 * @param self Initialized producer with live input and control buffers of at least base.bufsize samples.
 * Processing ignores stream activity. Use independently scheduled asig_output objects to copy bands and
 * apply arithmetic; reading a descriptor never advances this producer.
 */
void asig_band_splitter_process(asig_band_splitter *self);

/**
 * @brief Borrow one stable raw band descriptor without advancing processing.
 * @param self Initialized producer, or NULL.
 * @param band Zero-based band index less than bands.
 * @return Descriptor valid until producer destruction, or NULL for invalid storage/index. Samples are
 * overwritten by subsequent process calls. Keep the producer alive while consumers use the descriptor.
 */
const asig_stream *asig_band_splitter_get_output(const asig_band_splitter *self, size_t band);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_BAND_SPLITTER_H
