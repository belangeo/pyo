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

/** @file notein_rec.h
 * @brief Native NoteinRec processing and owned recording/playback state.
 */
#ifndef ASIG_NOTEIN_REC_H
#define ASIG_NOTEIN_REC_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Captured pitch/velocity change and its timestamp in seconds. */
typedef struct
{
    double seconds; /**< Timestamp, preserving a float sample-counter conversion before division. */
    asig_sample pitch; /**< Recorded pitch value. */
    asig_sample velocity; /**< Recorded velocity value. */
} asig_notein_event;

/**
 * @brief Records note input values for export to a text file.
 *
 * Each exported line contains the absolute time in seconds, pitch and normalized velocity. Pitch can be
 * a MIDI note number, a frequency in Hz or a transposition factor, following the scale of the recorded
 * note input. Capture and file writing are separate operations; the host starts recording through stream
 * scheduling.
 *
 * Initialize before use; keep initialized storage stationary. Serialize all rendering, edits,
 * preparation and destruction. Providers outlive their connections. Initialization leaves the
 * stream inactive/unregistered and snapshots the rate/block length. Processing allocates nothing
 * and invokes no host callbacks or file I/O. Use base scheduling; capture output stays zero and
 * base output arithmetic is not applied.
 * Call prepare before each block outside rendering to grow indefinite history. Capacity failure
 * leaves history unchanged; unprepared processing stops the stream and sets status without consuming input.
 * Reset restarts time while retaining the accumulated history and last pitch/velocity.
 *
 * NoteinRec with owned buffers and borrowed live source descriptors.
 */
typedef struct
{
    asig_object base; /**< Owned output, scheduling, allocator and arithmetic. */
    const asig_stream *pitch; /**< Borrowed live pitch stream. */
    const asig_stream *velocity; /**< Borrowed live velocity stream. */
    asig_sample last_pitch; /**< Last captured pitch; retained across reset. */
    asig_sample last_velocity; /**< Last captured velocity; retained across reset. */
    uint64_t time; /**< Source samples since the latest reset. */
    size_t count; /**< Number of captured changes, retained across reset. */
    size_t capacity; /**< Prepared event-history capacity. */
    asig_notein_event *events; /**< Owned append-only change history. */
    asig_status status; /**< Last preparation or processing outcome. */
} asig_notein_rec;

/**
 * @brief Atomically replace borrowed input connections, preserving numerical history.
 * @param self Initialized object with retained providers, except init/destroy as specified below.
 * @param pitch Borrowed readable pitch source with at least the configured block length.
 * @param velocity Borrowed readable velocity source with at least the configured block length.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve prior settings and owned history.
 */
asig_status asig_notein_rec_set_inputs(asig_notein_rec *self, const asig_stream *pitch, const asig_stream *velocity);

/**
 * @brief Prepare enough history capacity for one future block outside rendering.
 * @param self Initialized object with retained providers, except init/destroy as specified below.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve prior settings and owned history.
 */
asig_status asig_notein_rec_prepare(asig_notein_rec *self);

/**
 * @brief Process one complete block using prepared storage and retained providers.
 * @param self Initialized object with retained providers, except init/destroy as specified below.
 */
void asig_notein_rec_process(asig_notein_rec *self);

/**
 * @brief Restart sample time while retaining history and the last recorded pitch/velocity.
 * @param self Initialized object with retained providers, except init/destroy as specified below.
 */
void asig_notein_rec_reset(asig_notein_rec *self);

/**
 * @brief Initialize uninitialized or destroyed storage; failure leaves it safe to destroy.
 * @param self Uninitialized or destroyed storage; keep initialized storage stationary; failure leaves it destroyable.
 * @param sample_rate Finite positive sample rate in Hz.
 * @param frames Positive block length in samples; all allocation products must fit size_t.
 * @param pitch Borrowed readable pitch source with at least the configured block length.
 * @param velocity Borrowed readable velocity source with at least the configured block length.
 * @param allocator Callbacks to copy, or NULL for defaults; context remains host-owned and outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve prior settings and owned history.
 */
asig_status asig_notein_rec_init(
    asig_notein_rec *self,
    double sample_rate,
    int frames,
    const asig_stream *pitch,
    const asig_stream *velocity,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from effective server configuration without registering a stream.
 * @param self Uninitialized or destroyed storage; keep initialized storage stationary; failure leaves it destroyable.
 * @param server Initialized server whose effective sample rate and block length are copied; NULL fails.
 * @param pitch Borrowed readable pitch source with at least the configured block length.
 * @param velocity Borrowed readable velocity source with at least the configured block length.
 * @param allocator Callbacks to copy, or NULL for defaults; context remains host-owned and outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve prior settings and owned history.
 */
asig_status asig_notein_rec_init_from_server(
    asig_notein_rec *self,
    const asig_server *server,
    const asig_stream *pitch,
    const asig_stream *velocity,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release owned buffers; NULL, zeroed and repeated destruction are accepted.
 * @param self Initialized, zeroed or destroyed storage, or NULL; disconnect consumers before destruction.
 */
void asig_notein_rec_destroy(asig_notein_rec *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_NOTEIN_REC_H
