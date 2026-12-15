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

/** @file pv_synth.h
 * @brief Native phase-vocoder processing and frame storage.
 */
#ifndef ASIG_PV_SYNTH_H
#define ASIG_PV_SYNTH_H

#include "pv_object.h"
#include "object.h"
#include "window.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Phase Vocoder synthesis object.
 *
 * PVSynth takes a phase vocoder stream as its input and performed the spectral to time domain conversion
 * on it. This step converts phase vocoder magnitude and true frequency's streams back to a real signal.
 *
 * Owned synthesis state; hosts serialize edits and keep borrowed inputs alive.
 */
typedef struct
{
    asig_object base; /**< Owned scheduled audio output and arithmetic. */
    const asig_pv_stream *input; /**< Borrowed PV source. */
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
    asig_sample ampscl; /**< Overlap amplitude scaling. */
    asig_sample *output_buffer; /**< Borrowed synthesis hop-output workspace region. */
    asig_sample *output_accum; /**< Borrowed overlap-add workspace region. */
    asig_sample *sum_phase; /**< Borrowed accumulated synthesis phases, in radians. */
} asig_pv_synth;

/**
 * @brief Initialize an inactive processor without registering its stream.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive effective rate in Hz.
 * @param frames Positive fixed samples per block.
 * @param input Borrowed initialized PV source matching rate/block configuration; keep owner alive while connected.
 * @param window_type Window shape; unrecognized values use Hann.
 * @param allocator Callbacks to copy, or NULL for standard allocation; may point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure preserves owned storage.
 */
asig_status asig_pv_synth_init(
    asig_pv_synth *self,
    double sample_rate,
    int frames,
    const asig_pv_stream *input,
    asig_window_type window_type,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from effective server configuration without registration.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param server Initialized server whose effective configuration is snapshotted.
 * @param input Borrowed initialized PV source matching rate/block configuration; keep owner alive while connected.
 * @param window_type Window shape; unrecognized values use Hann.
 * @param allocator Callbacks to copy, or NULL for standard allocation; may point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure preserves owned storage.
 */
asig_status asig_pv_synth_init_from_server(
    asig_pv_synth *self,
    const asig_server *server,
    const asig_pv_stream *input,
    asig_window_type window_type,
    const asig_allocator *allocator
);

/**
 * @brief Prepare a borrowed source and dimension-dependent workspace before processing; may allocate.
 * @param self Initialized synthesizer; serialize with rendering.
 * @param input Live compatible descriptor; keep owner alive. Same dimensions preserve synthesis history.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure preserves owned storage.
 */
asig_status asig_pv_synth_prepare_input(asig_pv_synth *self, const asig_pv_stream *input);

/**
 * @brief Regenerate the window in place without resetting FIFO or phase history.
 * @param self Initialized processor.
 * @param window_type Window shape, with Hann fallback for unknown values.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves owned workspace allocated.
 */
asig_status asig_pv_synth_set_window(asig_pv_synth *self, asig_window_type window_type);

/**
 * @brief Process one block without allocating; preparation and borrowed storage must remain valid.
 * @param self Initialized prepared processor; hosts serialize access. Failure suppresses invalid output.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure leaves owned workspace allocated.
 */
asig_status asig_pv_synth_process(asig_pv_synth *self);

/**
 * @brief Unregister and free owned storage after consumers disconnect.
 * @param self Initialized, zeroed or destroyed object; NULL is accepted.
 */
void asig_pv_synth_destroy(asig_pv_synth *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_PV_SYNTH_H
