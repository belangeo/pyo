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

/** @file control_rec.h
 * @brief Native ControlRec processing and owned recording/playback state.
 */
#ifndef ASIG_CONTROL_REC_H
#define ASIG_CONTROL_REC_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Records control values for export to a text file.
 *
 * Samples an input signal at the configured control rate. Each exported line contains the absolute time
 * in seconds and the sampled value. Capture and file writing are separate operations; the host starts
 * recording through stream scheduling.
 *
 * Initialize before use; keep initialized storage stationary. Serialize all rendering, edits,
 * preparation and destruction. Providers outlive their connections. Initialization leaves the
 * stream inactive/unregistered and snapshots the rate/block length. Processing allocates nothing
 * and invokes no host callbacks or file I/O. Use base scheduling; capture output stays zero and
 * base output arithmetic is not applied.
 * Call prepare before each block outside rendering to grow indefinite history. Capacity failure
 * leaves history unchanged; unprepared processing stops the stream and sets status without consuming input.
 * Fixed recordings contain trunc(duration*rate+1) samples with an initially zero tail. Reset
 * restarts the time/count for fixed recording; indefinite recording keeps its accumulated history.
 *
 * ControlRec with owned buffers and borrowed live source descriptors.
 */
typedef struct
{
    asig_object base; /**< Owned output, scheduling, allocator and arithmetic. */
    const asig_stream *input; /**< Borrowed source with at least base.bufsize samples. */
    asig_sample duration; /**< Positive fixed recording duration in seconds, or zero for indefinite recording. */
    int rate; /**< Requested control samples per second. */
    int modulo; /**< Truncated sample-rate/rate period, at least one sample. */
    uint64_t time; /**< Elapsed source samples since the latest reset. */
    size_t count; /**< Recorded sample count. */
    size_t size; /**< Fixed recording length, or zero for indefinite recording. */
    size_t capacity; /**< Prepared history capacity in samples. */
    asig_sample *buffer; /**< Owned recorded values; fixed tails are initially zero. */
    asig_status status; /**< Last preparation or processing outcome. */
} asig_control_rec;

/**
 * @brief Replace the borrowed input without resetting recording history.
 * @param self Initialized object with retained providers, except init/destroy as specified below.
 * @param input Borrowed readable source with at least the configured block length; retain its owner.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve prior settings and owned history.
 */
asig_status asig_control_rec_set_input(asig_control_rec *self, const asig_stream *input);

/**
 * @brief Prepare enough history capacity for one future block outside rendering.
 * @param self Initialized object with retained providers, except init/destroy as specified below.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve prior settings and owned history.
 */
asig_status asig_control_rec_prepare(asig_control_rec *self);

/**
 * @brief Process one complete block using prepared storage and retained providers.
 * @param self Initialized object with retained providers, except init/destroy as specified below.
 */
void asig_control_rec_process(asig_control_rec *self);

/**
 * @brief Restart sample time; fixed recording also resets its write count, preserving stored samples.
 * @param self Initialized object with retained providers, except init/destroy as specified below.
 */
void asig_control_rec_reset(asig_control_rec *self);

/**
 * @brief Initialize uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param self Uninitialized or destroyed storage; keep initialized storage stationary; failure leaves it destroyable.
 * @param sample_rate Finite positive sample rate in Hz.
 * @param frames Positive block length in samples; all allocation products must fit size_t.
 * @param input Borrowed readable source with at least the configured block length; retain its owner.
 * @param rate Positive requested values per second; trunc(sample_rate/rate) must be in [1,INT_MAX].
 * @param duration Finite nonnegative seconds, converted to sample precision; zero selects indefinite recording.
 * @param allocator Callbacks to copy, or NULL for defaults; context remains host-owned and outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve prior settings and owned history.
 */
asig_status asig_control_rec_init(
    asig_control_rec *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int rate,
    double duration,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from effective server configuration without registering a stream.
 * @param self Uninitialized or destroyed storage; keep initialized storage stationary; failure leaves it destroyable.
 * @param server Initialized server whose effective sample rate and block length are copied; NULL fails.
 * @param input Borrowed readable source with at least the configured block length; retain its owner.
 * @param rate Positive requested values per second; trunc(sample_rate/rate) must be in [1,INT_MAX].
 * @param duration Finite nonnegative seconds, converted to sample precision; zero selects indefinite recording.
 * @param allocator Callbacks to copy, or NULL for defaults; context remains host-owned and outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve prior settings and owned history.
 */
asig_status asig_control_rec_init_from_server(
    asig_control_rec *self,
    const asig_server *server,
    const asig_stream *input,
    int rate,
    double duration,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release owned buffers; NULL, zeroed and repeated destruction are accepted.
 * @param self Initialized, zeroed or destroyed storage, or NULL; disconnect consumers before destruction.
 */
void asig_control_rec_destroy(asig_control_rec *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_CONTROL_REC_H
