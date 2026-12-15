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

/** @file mirror.h
 * @brief Repeated reflection of audio into a scalar or audio-controlled interval.
 */
#ifndef ASIG_MIRROR_H
#define ASIG_MIRROR_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Reflects the signal that exceeds the `min` and `max` thresholds.
 *
 * This object is useful for table indexing or for clipping and modeling an audio signal.
 *
 * Keep initialized objects at stable addresses and serialize all access. Stored scalar bounds remain double
 * precision until the selected kernel narrows them to sample precision. Defaults are min 0 and max 1.
 *
 * Owned mirror processor with borrowed input and boundary streams.
 */
typedef struct asig_mirror
{
    asig_object base; /**< @brief Owned output, arithmetic and scheduling. */
    const asig_stream *input; /**< @brief Borrowed input with at least base.bufsize samples. */
    double min; /**< @brief Retained scalar lower boundary, initially zero. */
    double max; /**< @brief Retained scalar upper boundary, initially one. */
    const asig_stream *min_stream; /**< @brief Borrowed per-sample lower boundary, or NULL in scalar mode. */
    const asig_stream *max_stream; /**< @brief Borrowed per-sample upper boundary, or NULL in scalar mode. */
    void (*kernel)(struct asig_mirror *self); /**< @brief Cached kernel selected by the boundary setters. */
} asig_mirror;

/** @brief Initialize inactive, unregistered state with a zeroed output and default boundaries [0, 1].
 * Destroy before reinitialization. Input and allocator context remain caller-owned.
 * @param self Fresh or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing sample rate in Hz.
 * @param frames Positive block length in samples; allocation byte count must fit size_t.
 * @param input Borrowed initialized input with at least frames samples; keep its descriptor and storage alive.
 * @param allocator Copied callbacks, or NULL for defaults; context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid configuration, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_mirror_init(
    asig_mirror *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
);

/** @brief Initialize with a snapshot of the server's effective rate and block size without registration.
 * Defaults, ownership and failure behavior match the explicit initializer.
 * @param self Fresh or destroyed storage.
 * @param server Initialized server with valid effective configuration; borrowed only for this call.
 * @param input Borrowed initialized input with at least the effective block size in samples.
 * @param allocator Copied callbacks, or NULL for defaults; context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_mirror_init_from_server(
    asig_mirror *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
);

/** @brief Unregister, release output storage and zero state; repeated calls are safe.
 * @param self Initialized, zeroed or failed-initialization storage; NULL is accepted. Disconnect users first.
 */
void asig_mirror_destroy(asig_mirror *self);

/** @brief Replace borrowed input without altering boundaries, arithmetic or scheduling.
 * @param self Initialized processor.
 * @param input Initialized stream with at least base.bufsize samples disjoint from output storage.
 * Keep its descriptor and sample storage alive until replacement or destruction.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous connection.
 */
asig_status asig_mirror_set_input(asig_mirror *self, const asig_stream *input);

/** @brief Set the scalar min boundary and disconnect its audio source.
 * @param self Initialized processor.
 * @param value Boundary in input signal units; all double values, including nonfinite values, are retained.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT if self is not initialized.
 */
asig_status asig_mirror_set_min(asig_mirror *self, double value);

/** @brief Select an audio-rate min boundary without changing the retained scalar.
 * @param self Initialized processor.
 * @param source Initialized stream providing at least base.bufsize samples,
 * or NULL to restore the retained scalar. Keep a non-NULL descriptor and storage alive while connected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous source and mode.
 */
asig_status asig_mirror_set_min_stream(asig_mirror *self, const asig_stream *source);

/** @brief Set the scalar max boundary and disconnect its audio source.
 * @param self Initialized processor.
 * @param value Boundary in input signal units; all double values, including nonfinite values, are retained.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT if self is not initialized.
 */
asig_status asig_mirror_set_max(asig_mirror *self, double value);

/** @brief Select an audio-rate max boundary without changing the retained scalar.
 * @param self Initialized processor.
 * @param source Initialized stream providing at least base.bufsize samples,
 * or NULL to restore the retained scalar. Keep a non-NULL descriptor and storage alive while connected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous source and mode.
 */
asig_status asig_mirror_set_max_stream(asig_mirror *self, const asig_stream *source);

/** @brief Generate exactly base.bufsize samples and apply shared arithmetic without allocation.
 * Runs regardless of stream activity. Reversed or equal bounds output their sample-precision average.
 * Stalled two-cycle reflections, including endless infinite reflections, emit NaN instead of looping forever.
 * Other IEEE arithmetic and documented operation order are preserved.
 * @param self Initialized processor with every borrowed source still alive. Serialize processing and setters.
 */
void asig_mirror_process(asig_mirror *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_MIRROR_H
