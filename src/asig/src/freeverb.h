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

/** @file freeverb.h
 * @brief Eight-comb, four-allpass reverberation with audio-rate controls.
 */
#ifndef ASIG_FREEVERB_H
#define ASIG_FREEVERB_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Fixed delay-line counts in the reverb network. */
enum
{
    ASIG_FREEVERB_COMBS = 8, /**< Parallel damped comb lines. */
    ASIG_FREEVERB_ALLPASSES = 4 /**< Serial allpass lines. */
};

/**
 * @brief Implementation of Jezar's Freeverb.
 *
 * Freeverb is a reverb unit generator based on Jezar's public domain C++ sources, composed of eight
 * parallel comb filters, followed by four allpass units in series. Filters on each stream are slightly
 * detuned in order to create multi-channel effects.
 *
 * Keep initialized storage at a stable address and serialize all access. Sources and their owners must
 * outlive connections. Controls default to 0.5 and retain double scalar values until kernel conversion.
 * Processing clips finite/infinite controls to the unit interval; NaN values retain their floating-point
 * propagation through the network and mix. Reset clears the tail; stop/play retains it. Tuning uses fixed
 * delays scaled from 44100 Hz, rounded at sample precision. Instances do not generate random values.
 *
 * Owned reverberation state with borrowed input and control streams.
 */
typedef struct asig_freeverb
{
    asig_object base; /**< Owned stream, output, configuration and arithmetic. */
    void (*process)(struct asig_freeverb *self); /**< Cached control-rate kernel. */
    const asig_stream *input; /**< Borrowed audio input. */
    double size; /**< Scalar room amount, initially 0.5. */
    const asig_stream *size_stream; /**< Optional borrowed audio-rate room control. */
    double damp; /**< Scalar damping amount, initially 0.5. */
    const asig_stream *damp_stream; /**< Optional borrowed audio-rate damping control. */
    double mix; /**< Scalar wet fraction, initially 0.5. */
    const asig_stream *mix_stream; /**< Optional borrowed audio-rate wet fraction. */
    int comb_samples[ASIG_FREEVERB_COMBS]; /**< Positive ring lengths in samples. */
    int comb_pos[ASIG_FREEVERB_COMBS]; /**< Next comb read/write positions. */
    asig_sample comb_filter_state[ASIG_FREEVERB_COMBS]; /**< Damping memories. */
    asig_sample *comb_buffer[ASIG_FREEVERB_COMBS]; /**< Comb rings within storage. */
    int allpass_samples[ASIG_FREEVERB_ALLPASSES]; /**< Positive allpass ring lengths. */
    int allpass_pos[ASIG_FREEVERB_ALLPASSES]; /**< Next allpass read/write positions. */
    asig_sample *allpass_buffer[ASIG_FREEVERB_ALLPASSES]; /**< Allpass rings within storage. */
    asig_sample *storage; /**< Owned zero-initialized delay and scratch allocation. */
    size_t storage_samples; /**< Checked size of storage in samples. */
    asig_sample *scratch; /**< Owned block workspace within storage. */
} asig_freeverb;

/**
 * @brief Initialize an inactive, unregistered reverb with silent delay lines and unit arithmetic.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive rate in Hz; every rounded tuning delay must have at least one sample and fit int.
 * @param frames Positive processing block length in samples; workspace products must fit size_t.
 * @param input Borrowed readable stream of at least frames samples; its owner must outlive the connection.
 * @param allocator Callbacks to copy, or NULL for standard allocation; context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid dimensions/sources, or ASIG_OUT_OF_MEMORY. No RNG is used.
 */
asig_status asig_freeverb_init(
    asig_freeverb *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registering a stream.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param server Initialized server; later configuration changes do not reconfigure this instance.
 * @param input Borrowed readable stream matching the effective block length; owner outlives the connection.
 * @param allocator Callbacks to copy, or NULL for standard allocation; context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_freeverb_init_from_server(
    asig_freeverb *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release all owned storage; consumers must disconnect first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_freeverb_destroy(asig_freeverb *self);

/**
 * @brief Process one block through the selected control kernel and cached output arithmetic.
 * @param self Initialized reverb with live borrowed sources. Serialize processing, setters and destruction; no allocation occurs.
 */
void asig_freeverb_process(asig_freeverb *self);

/**
 * @brief Clear delay lines, positions and comb damping memories without changing controls or scheduling.
 * @param self Initialized reverb, zeroed/destroyed storage, or NULL. The current output block and RNG state are unchanged.
 */
void asig_freeverb_reset(asig_freeverb *self);

/**
 * @brief Replace the borrowed audio input without clearing the reverb tail.
 * @param self Initialized reverb.
 * @param input Readable stream of at least base.bufsize samples; its owner must outlive the connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_freeverb_set_input(asig_freeverb *self, const asig_stream *input);

/**
 * @brief Set a scalar or audio-rate size control without clearing history.
 * @param self Initialized reverb.
 * @param value Room feedback amount; nominally 0 through 1, clipped during processing. Used only when source is NULL.
 * @param source Optional readable stream of at least base.bufsize samples, sampled each frame; owner outlives the connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the scalar, source and cached dispatch.
 */
asig_status asig_freeverb_set_size(asig_freeverb *self, double value, const asig_stream *source);

/**
 * @brief Set a scalar or audio-rate damp control without clearing history.
 * @param self Initialized reverb.
 * @param value High-frequency damping amount; nominally 0 through 1, clipped during processing. Used only when source is NULL.
 * @param source Optional readable stream of at least base.bufsize samples, sampled each frame; owner outlives the connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the scalar, source and cached dispatch.
 */
asig_status asig_freeverb_set_damp(asig_freeverb *self, double value, const asig_stream *source);

/**
 * @brief Set a scalar or audio-rate mix control without clearing history.
 * @param self Initialized reverb.
 * @param value Wet fraction, using square-root wet/dry gains; nominally 0 through 1, clipped during processing. Used only when source is NULL.
 * @param source Optional readable stream of at least base.bufsize samples, sampled each frame; owner outlives the connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the scalar, source and cached dispatch.
 */
asig_status asig_freeverb_set_mix(asig_freeverb *self, double value, const asig_stream *source);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_FREEVERB_H
