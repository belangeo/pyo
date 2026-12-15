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

/** @file cvl_verb.h
 * @brief Native cvl verb processing.
 */
#ifndef ASIG_CVL_VERB_H
#define ASIG_CVL_VERB_H

#include "object.h"
#include "fft_kernel.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Convolution based reverb.
 *
 * CvlVerb implements convolution based on a uniformly partitioned overlap-save algorithm. This object
 * can be used to convolve an input signal with an impulse response soundfile to simulate real acoustic
 * spaces.
 *
 * Borrowed sources must outlive connections. Initialize before use; disconnect consumers before destruction.
 *
 * Owned cvl verb state. Keep at a stable address; serialize processing and edits.
 */
typedef struct asig_cvl_verb
{
    void (*process)(struct asig_cvl_verb *self); /**< Cached scalar/audio mix kernel. */
    asig_object base; /**< Owned audio output, arithmetic and scheduling. */
    const asig_stream *input; /**< Borrowed input. */
    asig_sample bal; /**< Scalar wet/dry mix. */
    const asig_stream *bal_source; /**< Optional borrowed audio-rate mix. */
    int size; /**< Partition length in samples. */
    int size2; /**< Transform length, twice size. */
    int incount; /**< Current partition offset. */
    int num_iter; /**< Number of impulse partitions. */
    int current_iter; /**< Current accumulation partition. */
    asig_sample *storage; /**< Owned sample workspace and impulse transforms. */
    asig_sample **partitions; /**< Owned partition pointer workspace. */
    asig_sample *inframe; /**< Transform input. */
    asig_sample *outframe; /**< Transform output. */
    asig_sample *last_half_frame; /**< Previous input partition. */
    asig_sample *input_buffer; /**< Current input partition. */
    asig_sample *output_buffer; /**< Current wet output. */
    asig_sample *real; /**< Input spectrum real bins. */
    asig_sample *imag; /**< Input spectrum imaginary bins. */
    asig_sample *twiddle[4]; /**< Split-radix coefficients. */
    asig_sample **impulse_real; /**< Prepared impulse real bins. */
    asig_sample **impulse_imag; /**< Prepared impulse imaginary bins. */
    asig_sample **accum_real; /**< Accumulation real bins. */
    asig_sample **accum_imag; /**< Accumulation imaginary bins. */
} asig_cvl_verb;

/**
 * @brief Initialize inactive partitioned convolution from prepared mono samples.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive rate in Hz. No impulse resampling occurs.
 * @param frames Positive block length in samples.
 * @param input Borrowed readable input of at least frames samples; owner outlives connection.
 * @param impulse Nonempty mono sample array copied into owned FFT partitions; may be freed after return.
 * @param impulse_frames Positive number of impulse samples; partition counts must fit int.
 * @param size Power of two partition length, at least frames and at least 2; twice size must be a supported FFT length.
 * @param allocator Callbacks to copy, or NULL for standard allocation.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; no streams are registered.
 */
asig_status asig_cvl_verb_init(
    asig_cvl_verb *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_sample *impulse,
    size_t impulse_frames,
    int size,
    const asig_allocator *allocator
);

/**
 * @brief Replace the borrowed audio source.
 * @param self Initialized processor.
 * @param input Readable stream of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves connection.
 */
asig_status asig_cvl_verb_set_input(asig_cvl_verb *self, const asig_stream *input);

/**
 * @brief Set a scalar or audio-rate wet/dry mix.
 * @param self Initialized processor.
 * @param value Scalar mix; clamped to 0 through 1 during processing.
 * @param source Optional readable stream overriding value; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves control.
 */
asig_status asig_cvl_verb_set_bal(asig_cvl_verb *self, double value, const asig_stream *source);

/**
 * @brief Process one block with native output arithmetic and no allocation.
 * @param self Initialized processor with live source/control connections. Retains legacy partition-boundary timing.
 */
void asig_cvl_verb_process(asig_cvl_verb *self);

/**
 * @brief Unregister and release owned storage.
 * @param self Initialized, zeroed, or destroyed storage; NULL is accepted.
 */
void asig_cvl_verb_destroy(asig_cvl_verb *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_CVL_VERB_H
