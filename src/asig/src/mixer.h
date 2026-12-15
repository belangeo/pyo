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

/** @file mixer.h
 * @brief Ordered multichannel routing mixer with sample gain ramps.
 */
#ifndef ASIG_MIXER_H
#define ASIG_MIXER_H

#include "multi_output.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/* Opaque internal routing entry, owned by the mixer. */
struct asig_mixer_input;

/**
 * @brief Audio mixer.
 *
 * Mixer mixes multiple inputs to an arbitrary number of outputs with independent amplitude values per
 * mixing channel and a user defined portamento applied on amplitude changes.
 *
 * Ordered routing mixer; controls and gain ramps live entirely in native storage.
 */
typedef struct
{
    asig_multi_output base; /**< Owned planar output and scheduler. */
    struct asig_mixer_input *inputs; /**< Owned insertion-ordered route list. */
    double time; /**< Ramp duration in seconds, converted at sample precision. */
    int time_step; /**< Positive ramp length in samples. */
} asig_mixer;

/**
 * @brief Initialize an inactive mixer with zero output and no routes.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive sample rate in Hz.
 * @param frames Positive block length in samples.
 * @param outputs Positive fixed output count; products must fit int and size_t.
 * @param time Finite nonnegative ramp duration in seconds; sub-sample durations use one sample.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve existing state.
 */
asig_status asig_mixer_init(
    asig_mixer * self,
    double sample_rate,
    int frames,
    int outputs,
    double time,
    const asig_allocator * allocator
);

/**
 * @brief Initialize from the effective server configuration.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param server Initialized server whose effective rate and block size are copied.
 * @param outputs Positive fixed output count.
 * @param time Finite nonnegative ramp duration in seconds.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve existing state.
 */
asig_status asig_mixer_init_from_server(
    asig_mixer * self,
    const asig_server * server,
    int outputs,
    double time,
    const asig_allocator * allocator
);

/**
 * @brief Append an input, or replace an existing input and reset all its gains.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param key Host-assigned input identity; has no numerical effect on gain processing.
 * @param input Borrowed readable stream with at least frames samples; keep its owner alive while connected.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve existing state.
 */
asig_status asig_mixer_set_input(asig_mixer * self, uint64_t key, const asig_stream * input);

/**
 * @brief Remove a route and its gain history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param key Host-assigned input identity; has no numerical effect on gain processing.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_mixer_remove_input(asig_mixer * self, uint64_t key);

/**
 * @brief Set a target gain; its ramp starts at the next processed block.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param key Host-assigned input identity; has no numerical effect on gain processing.
 * @param channel Zero-based output index.
 * @param amplitude Finite target amplitude representable at sample precision; may be negative.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_mixer_set_amp(asig_mixer * self, uint64_t key, size_t channel, double amplitude);

/**
 * @brief Read a target gain without changing its ramp.
 * @param self Initialized mixer.
 * @param key Host-assigned input identity; has no numerical effect on gain processing.
 * @param channel Zero-based output index.
 * @param amplitude Non-NULL destination for the current target gain.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_mixer_get_amp(const asig_mixer * self, uint64_t key, size_t channel, double * amplitude);

/**
 * @brief Change ramp time and mark existing ramps to reach their target on the next sample unless retargeted.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param time Finite nonnegative seconds; converted at sample precision, at least one sample and at most INT_MAX samples.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve existing state.
 */
asig_status asig_mixer_set_time(asig_mixer * self, double time);

/**
 * @brief Clear outputs, then accumulate routes in insertion order and advance gain ramps.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 */
void asig_mixer_process(asig_mixer * self);

/**
 * @brief Unregister and release routes and output blocks; borrowed providers are unchanged.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_mixer_destroy(asig_mixer * self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_MIXER_H
