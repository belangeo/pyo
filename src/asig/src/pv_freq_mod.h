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

/** @file pv_freq_mod.h
 * @brief PVFreqMod native phase-vocoder processor.
 */
#ifndef ASIG_PV_FREQ_MOD_H
#define ASIG_PV_FREQ_MOD_H

#include "pv_object.h"
#include "object.h"
#include "table.h"
#include "random.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Performs frequency independent frequency modulations.
 *
 * PVFreqMod modulates the frequency of each bin of a pv stream with an independent oscillator.
 * `basefreq` and `spread` are used to derive the frequency of each modulating oscillator.
 *
 * Internally, the following operations are applied to derive oscillator frequencies (`i` is the bin
 * number):
 *
 * @code{.unparsed}
 * spread = spread * 0.001 + 1.0
 * @endcode
 *
 * @code{.unparsed}
 * f_i = basefreq * pow(spread, i)
 * @endcode
 *
 * Do not move initialized storage. Keep all connected providers and their descriptors alive until
 * disconnection; hosts serialize edits and rendering. Processing allocates nothing and invokes no host code.
 * Call prepare_input outside processing when upstream dimensions change. Same-dimension replacement
 * retains history; changed dimensions reset it. Register each scheduling stream once in graph order.
 *
 * PVFreqMod with borrowed sources and owned prepared workspace.
 */
typedef struct asig_pv_freq_mod
{
    asig_pv_object base; /**< Owned output, configuration and scheduler. */
    const asig_pv_stream *input; /**< Borrowed first spectral source. */
    double basefreq; /**< Scalar control before sample conversion. */
    const asig_stream *basefreq_stream; /**< Optional borrowed sample-rate control. */
    double spread; /**< Scalar control before sample conversion. */
    const asig_stream *spread_stream; /**< Optional borrowed sample-rate control. */
    double depth; /**< Scalar control before sample conversion. */
    const asig_stream *depth_stream; /**< Optional borrowed sample-rate control. */
    int size; /**< Prepared FFT length in samples. */
    int olaps; /**< Prepared overlap row count. */
    int hsize; /**< Prepared number of spectral bins (size/2). */
    int hopsize; /**< Prepared hop length in samples. */
    int overcount; /**< Next overlap row to process. */
    asig_sample factor; /**< Wavetable phase increment per Hz at one spectral hop. */
    asig_sample *table; /**< Owned guarded 8193-sample oscillator waveform. */
    asig_sample *pointers; /**< Owned-workspace views of per-bin normalized or wavetable phase positions. */
    int update; /**< Nonzero when a control edit requires workspace reset. */
    asig_sample *workspace; /**< Owned contiguous algorithm workspace, or NULL when none is needed. */
    uint32_t seed; /**< Owned fallback random state. */
    uint32_t *random_state; /**< Borrowed shared state, or NULL to select seed. */
    void (*process_kernel)(struct asig_pv_freq_mod *self); /**< Cached scalar/audio kernel. */
} asig_pv_freq_mod;

/**
 * @brief Initialize inactive unregistered output and prepare algorithm workspace.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive sample rate in Hz.
 * @param frames Positive block length in samples.
 * @param input Borrowed live PV source with matching effective rate/block size; its owner outlives the connection.
 * @param shape Modulation waveform 0–7; unsupported values select sine.
 * @param random_state Optional borrowed RNG state shared with other processors; NULL uses an owned state initialized to one.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_pv_freq_mod_init(
    asig_pv_freq_mod *self,
    double sample_rate,
    int frames,
    const asig_pv_stream *input,
    int shape,
    uint32_t *random_state,
    const asig_allocator *allocator
);

/**
 * @brief Initialize with the effective server configuration, without registration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param server Initialized server whose effective rate and block size are copied.
 * @param input Borrowed live PV source with matching effective rate/block size; its owner outlives the connection.
 * @param shape Modulation waveform 0–7; unsupported values select sine.
 * @param random_state Optional borrowed RNG state shared with other processors; NULL uses an owned state initialized to one.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_pv_freq_mod_init_from_server(
    asig_pv_freq_mod *self,
    const asig_server *server,
    const asig_pv_stream *input,
    int shape,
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
asig_status asig_pv_freq_mod_prepare_input(asig_pv_freq_mod *self, const asig_pv_stream *input);

/**
 * @brief Process prepared frames without allocation or host calls; malformed/unprepared input suppresses output.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure invalidates the spectral block without freeing workspace.
 */
asig_status asig_pv_freq_mod_process(asig_pv_freq_mod *self);

/**
 * @brief Unregister and release owned output/workspace after downstream consumers disconnect.
 * @param self Initialized, zeroed or destroyed storage; NULL/repeated calls are accepted.
 */
void asig_pv_freq_mod_destroy(asig_pv_freq_mod *self);

/**
 * @brief Select scalar or audio control without resetting history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param value Base modulation rate in Hz. Scalar used only when source is NULL; must be finite.
 * @param source Optional borrowed compatible audio control, sampled at hop-ending offsets; keep its owner alive.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_pv_freq_mod_set_basefreq(asig_pv_freq_mod *self, double value, const asig_stream *source);

/**
 * @brief Select scalar or audio control without resetting history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param value Per-bin modulation-rate spread (scaled internally by .001). Scalar used only when source is NULL; must be finite.
 * @param source Optional borrowed compatible audio control, sampled at hop-ending offsets; keep its owner alive.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_pv_freq_mod_set_spread(asig_pv_freq_mod *self, double value, const asig_stream *source);

/**
 * @brief Select scalar or audio control without resetting history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param value Dimensionless frequency modulation depth. Scalar used only when source is NULL; must be finite.
 * @param source Optional borrowed compatible audio control, sampled at hop-ending offsets; keep its owner alive.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_pv_freq_mod_set_depth(asig_pv_freq_mod *self, double value, const asig_stream *source);

/**
 * @brief Refill the waveform using its RNG without resetting phase pointers.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param shape Waveform 0–7; unsupported values use sine.
 */
void asig_pv_freq_mod_set_shape(asig_pv_freq_mod *self, int shape);

/**
 * @brief Zero per-bin playback/modulation pointers without clearing recorded frames.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 */
void asig_pv_freq_mod_reset(asig_pv_freq_mod *self);

/**
 * @brief Select a borrowed shared RNG or restore the owned fallback state.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param state Shared state kept alive while connected; NULL selects self-owned state. Does not reseed or refill existing values.
 */
void asig_pv_freq_mod_set_random_state(asig_pv_freq_mod *self, uint32_t *state);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_PV_FREQ_MOD_H
