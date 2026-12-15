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

/** @file control_read.h
 * @brief Native ControlRead processing and owned recording/playback state.
 */
#ifndef ASIG_CONTROL_READ_H
#define ASIG_CONTROL_READ_H

#include "object.h"
#include "server.h"
#include "interpolation.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Reads control values previously stored in text files.
 *
 * Read sampled sound from a table, with optional looping mode.
 *
 * Initialize before use; keep initialized storage stationary. Serialize all rendering, edits,
 * preparation and destruction. Providers outlive their connections. Initialization leaves the
 * stream inactive/unregistered and snapshots the rate/block length. Processing allocates nothing
 * and invokes no host callbacks or file I/O. Use base scheduling and arithmetic where applicable.
 * Completion pulses bypass output arithmetic. A finished pass stops at the start of the next
 * processed block; that final block is still generated. Reset restarts indices/phase and enables playback.
 *
 * ControlRead with owned buffers and borrowed live source descriptors.
 */
typedef struct
{
    asig_object base; /**< Owned output, scheduling, allocator and arithmetic. */
    asig_sample *values; /**< Owned guarded snapshot of playback values. */
    size_t size; /**< Positive number of logical playback values. */
    int rate; /**< Requested values per second. */
    int modulo; /**< Truncated sample-rate/rate period in samples. */
    int loop; /**< One enables looping; zero selects a single pass. */
    int go; /**< Nonzero while playback is advancing. */
    size_t count; /**< Current value index. */
    uint64_t time; /**< Elapsed samples since restart or value replacement. */
    int interp; /**< Interpolation mode 0-4, where zero selects linear. */
    asig_interpolation_fn interpolate; /**< Cached interpolation kernel. */
    asig_sample *trigs_buffer; /**< Owned completion-pulse block before arithmetic. */
    asig_stream trigger; /**< Unscheduled descriptor over completion pulses. */
} asig_control_read;

/**
 * @brief Atomically copy playback values and reset index/time; retain the current playback-enabled state.
 * @param self Initialized object with retained providers, except init/destroy as specified below.
 * @param values Nonempty readable sample array copied before return; caller edits require another setter call.
 * @param count Positive logical sample count fitting checked allocation sizes.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve prior settings and owned history.
 */
asig_status asig_control_read_set_values(asig_control_read *self, const asig_sample *values, size_t count);

/**
 * @brief Change the polling period without resetting playback time or index.
 * @param self Initialized object with retained providers, except init/destroy as specified below.
 * @param rate Positive requested values per second; trunc(sample_rate/rate) must be in [1,INT_MAX].
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve prior settings and owned history.
 */
asig_status asig_control_read_set_rate(asig_control_read *self, int rate);

/**
 * @brief Change interpolation without resetting playback history.
 * @param self Initialized object with retained providers, except init/destroy as specified below.
 * @param mode Mode 0 linear default, 1 hold, 2 linear, 3 cosine, 4 cubic; other values fail.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve prior settings and owned history.
 */
asig_status asig_control_read_set_interp(asig_control_read *self, int mode);

/**
 * @brief Process one complete block using prepared storage and retained providers.
 * @param self Initialized object with retained providers, except init/destroy as specified below.
 */
void asig_control_read_process(asig_control_read *self);

/**
 * @brief Restart playback indices/time and enable playback; preserve the held value and owned buffers.
 * @param self Initialized object with retained providers, except init/destroy as specified below.
 */
void asig_control_read_reset(asig_control_read *self);

/**
 * @brief Change looping without resetting playback history.
 * @param self Initialized object with retained providers, except init/destroy as specified below.
 * @param loop Zero for a single pass or one for looping; other values fail.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve prior settings and owned history.
 */
asig_status asig_control_read_set_loop(asig_control_read *self, int loop);

/**
 * @brief Read the unscheduled completion pulse descriptor without advancing playback.
 * @param self Initialized object, or NULL; retain it while reading borrowed storage.
 * @return Borrowed storage, or NULL when unavailable/self is NULL; the descriptor stays valid until destruction and the block contents change during processing.
 */
const asig_stream *asig_control_read_get_trigger(const asig_control_read *self);

/**
 * @brief Initialize uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param self Uninitialized or destroyed storage; keep initialized storage stationary; failure leaves it destroyable.
 * @param sample_rate Finite positive sample rate in Hz.
 * @param frames Positive block length in samples; all allocation products must fit size_t.
 * @param values Nonempty readable sample array copied before return; caller edits require another setter call.
 * @param count Positive logical sample count fitting checked allocation sizes.
 * @param rate Positive requested values per second; trunc(sample_rate/rate) must be in [1,INT_MAX].
 * @param loop Zero for a single pass or one for looping; other values fail.
 * @param interp Mode 0 linear default, 1 hold, 2 linear, 3 cosine, 4 cubic; other values fail.
 * @param allocator Callbacks to copy, or NULL for defaults; context remains host-owned and outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve prior settings and owned history.
 */
asig_status asig_control_read_init(
    asig_control_read *self,
    double sample_rate,
    int frames,
    const asig_sample *values,
    size_t count,
    int rate,
    int loop,
    int interp,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from effective server configuration without registering a stream.
 * @param self Uninitialized or destroyed storage; keep initialized storage stationary; failure leaves it destroyable.
 * @param server Initialized server whose effective sample rate and block length are copied; NULL fails.
 * @param values Nonempty readable sample array copied before return; caller edits require another setter call.
 * @param count Positive logical sample count fitting checked allocation sizes.
 * @param rate Positive requested values per second; trunc(sample_rate/rate) must be in [1,INT_MAX].
 * @param loop Zero for a single pass or one for looping; other values fail.
 * @param interp Mode 0 linear default, 1 hold, 2 linear, 3 cosine, 4 cubic; other values fail.
 * @param allocator Callbacks to copy, or NULL for defaults; context remains host-owned and outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve prior settings and owned history.
 */
asig_status asig_control_read_init_from_server(
    asig_control_read *self,
    const asig_server *server,
    const asig_sample *values,
    size_t count,
    int rate,
    int loop,
    int interp,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release owned buffers; NULL, zeroed and repeated destruction are accepted.
 * @param self Initialized, zeroed or destroyed storage, or NULL; disconnect consumers before destruction.
 */
void asig_control_read_destroy(asig_control_read *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_CONTROL_READ_H
