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

/** @file pv_anal.h
 * @brief Native phase-vocoder processing and frame storage.
 */
#ifndef ASIG_PV_ANAL_H
#define ASIG_PV_ANAL_H

#include "pv_object.h"
#include "object.h"
#include "window.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Observe one completed frame synchronously, before FIFO shift and row advance.
 * @param object Borrowed host owner; must remain alive throughout callbacks.
 * @param magnitudes Borrowed bins magnitudes, valid only during this call.
 * @param frequencies Borrowed bins instantaneous frequencies in Hz, valid only during this call.
 * @param bins Number of readable bins, FFT size/2; excludes Nyquist.
 * @param offset Hop-ending sample index within the current block.
 * Do not destroy, move, recursively process or resize the active processor from this callback.
 */
typedef void (*asig_pv_frame_fn)(
    void *object,
    const asig_sample *magnitudes,
    const asig_sample *frequencies,
    int bins,
    int offset
);

/**
 * @brief Phase Vocoder analysis object.
 *
 * PVAnal takes an input sound and performs the phase vocoder analysis on it. This results in two
 * streams, one for the bin's magnitudes and the other for the bin's true frequencies. These two streams
 * are used by the PV object family to transform the input signal using spectral domain algorithms. The
 * last object in the phase vocoder chain must be a PVSynth to perform the spectral to time domain
 * conversion.
 *
 * Owned analysis state; hosts serialize edits and keep borrowed inputs alive.
 */
typedef struct
{
    asig_pv_object base; /**< Owned scheduled spectral output. */
    const asig_stream *input; /**< Borrowed audio source. */
    int size; /**< Prepared FFT length in samples. */
    int overlaps; /**< Prepared rotating frame-row count. */
    int hsize; /**< Number of spectral bins, size/2. */
    int hopsize; /**< Hop length in samples, size/overlaps. */
    int input_latency; /**< FIFO prefix length in samples, size-hopsize. */
    int overcount; /**< Next rotating overlap row. */
    asig_window_type window_type; /**< Analysis/synthesis window shape. */
    asig_sample factor; /**< Cached phase/frequency conversion factor. */
    asig_sample scale; /**< Cached bin-frequency or phase-step scale. */
    asig_sample *storage; /**< Owned contiguous numerical workspace. */
    asig_sample *inframe; /**< Borrowed transform input workspace region. */
    asig_sample *outframe; /**< Borrowed transform output workspace region. */
    asig_sample *real; /**< Borrowed real-bin workspace region. */
    asig_sample *imag; /**< Borrowed imaginary-bin workspace region. */
    asig_sample *window; /**< Borrowed prepared window workspace region. */
    asig_sample *twiddle[4]; /**< Prepared workspace trigonometric rows. */
    int incount; /**< FIFO write counter. */
    asig_sample *input_buffer; /**< Borrowed analysis FIFO workspace region. */
    asig_sample *last_phase; /**< Borrowed previous analysis phase region, in radians. */
    asig_pv_frame_fn on_frame; /**< Optional synchronous borrowed-frame notification. */
    void *object; /**< Borrowed frame-hook owner. */
} asig_pv_anal;

/**
 * @brief Initialize an inactive processor without registering its stream.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive effective rate in Hz.
 * @param frames Positive fixed samples per block.
 * @param input Borrowed initialized audio source matching rate/block configuration; keep owner alive while connected.
 * @param size Supported power-of-two FFT length at least eight.
 * @param overlaps Positive power of two no greater than size.
 * @param window_type Window shape; unrecognized values use Hann.
 * @param allocator Callbacks to copy, or NULL for standard allocation; may point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure preserves owned storage.
 */
asig_status asig_pv_anal_init(
    asig_pv_anal *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int size,
    int overlaps,
    asig_window_type window_type,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from effective server configuration without registration.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param server Initialized server whose effective configuration is snapshotted.
 * @param input Borrowed initialized audio source matching rate/block configuration; keep owner alive while connected.
 * @param size Supported power-of-two FFT length at least eight.
 * @param overlaps Positive power of two no greater than size.
 * @param window_type Window shape; unrecognized values use Hann.
 * @param allocator Callbacks to copy, or NULL for standard allocation; may point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure preserves owned storage.
 */
asig_status asig_pv_anal_init_from_server(
    asig_pv_anal *self,
    const asig_server *server,
    const asig_stream *input,
    int size,
    int overlaps,
    asig_window_type window_type,
    const asig_allocator *allocator
);

/**
 * @brief Prepare and atomically replace FFT/row storage, resetting FIFO, counts and phase history.
 * @param self Initialized analyzer.
 * @param size Supported FFT length.
 * @param overlaps Supported overlap count; descriptor address remains stable.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure preserves owned storage.
 */
asig_status asig_pv_anal_set_size(asig_pv_anal *self, int size, int overlaps);

/**
 * @brief Replace a borrowed audio connection without resetting analysis history.
 * @param self Initialized analyzer.
 * @param input Readable compatible stream; keep its owner alive while connected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the existing connection.
 */
asig_status asig_pv_anal_set_input(asig_pv_anal *self, const asig_stream *input);

/**
 * @brief Set a synchronous optional frame observer without changing DSP history.
 * @param self Initialized analyzer.
 * @param on_frame Frame observer, or NULL to disable; no ownership is taken.
 * @param object Borrowed observer owner; must outlive notification.
 */
void asig_pv_anal_set_frame_hook(asig_pv_anal *self, asig_pv_frame_fn on_frame, void *object);

/**
 * @brief Regenerate the window in place without resetting FIFO or phase history.
 * @param self Initialized processor.
 * @param window_type Window shape, with Hann fallback for unknown values.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves owned workspace allocated.
 */
asig_status asig_pv_anal_set_window(asig_pv_anal *self, asig_window_type window_type);

/**
 * @brief Process one block without allocating; preparation and borrowed storage must remain valid.
 * @param self Initialized prepared processor; hosts serialize access. Failure suppresses invalid output.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves owned workspace allocated.
 */
asig_status asig_pv_anal_process(asig_pv_anal *self);

/**
 * @brief Unregister and free owned storage after consumers disconnect.
 * @param self Initialized, zeroed or destroyed object; NULL is accepted.
 */
void asig_pv_anal_destroy(asig_pv_anal *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_PV_ANAL_H
