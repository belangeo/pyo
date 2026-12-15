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

/** @file pv_object.h
 * @brief Native phase-vocoder processing and frame storage.
 */
#ifndef ASIG_PV_OBJECT_H
#define ASIG_PV_OBJECT_H

#include "pv_stream.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Schedules a phase vocoder producer and publishes its spectral output.
 *
 * Owned scheduled PV producer; do not copy or move while connected.
 */
typedef struct
{
    asig_allocator allocator; /**< Copied allocation callbacks. */
    asig_stream stream; /**< Owned processing-only scheduling stream. */
    asig_pv_stream pv; /**< Stable descriptor borrowed by downstream consumers. */
    double sr; /**< Fixed rate in Hz. */
    int bufsize; /**< Fixed samples per block. */
    asig_sample **rows; /**< Owned row pointers for both planes. */
    asig_sample *samples; /**< Owned contiguous magnitude/frequency samples. */
    int *count; /**< Owned per-sample hop counters. */
} asig_pv_object;

/**
 * @brief Initialize an inactive PV producer with zero spectral frames and initial counters.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive rate in Hz.
 * @param frames Positive fixed block length in samples.
 * @param size Supported FFT size, power of two at least eight.
 * @param overlaps Positive power of two no greater than size.
 * @param allocator Callbacks to copy, or NULL for standard allocation; may point inside self.
 * @param process Optional processing callback; no stream is registered automatically.
 * @param object Borrowed callback owner kept alive throughout registration.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure preserves owned storage.
 */
asig_status asig_pv_object_init(
    asig_pv_object *self,
    double sample_rate,
    int frames,
    int size,
    int overlaps,
    const asig_allocator *allocator,
    void (*process)(void *object),
    void *object
);

/**
 * @brief Prepare and commit zero-filled replacement planes; descriptor address and schedule stay stable.
 * @param self Initialized producer; hosts serialize resizing and processing.
 * @param size Supported FFT length in samples.
 * @param overlaps Supported overlap count. Successful resizing resets counts to size-size/overlaps.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure preserves owned storage.
 */
asig_status asig_pv_object_resize(asig_pv_object *self, int size, int overlaps);

/**
 * @brief Unregister and free storage after consumers disconnect.
 * @param self Initialized, zeroed or destroyed producer; NULL is accepted.
 */
void asig_pv_object_destroy(asig_pv_object *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_PV_OBJECT_H
