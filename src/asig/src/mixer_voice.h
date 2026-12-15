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

/** @file mixer_voice.h
 * @brief Independent mixer output component.
 */
#ifndef ASIG_MIXER_VOICE_H
#define ASIG_MIXER_VOICE_H

#include "output.h"
#include "mixer.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Provides the mixed output channel output of asig_mixer.
 *
 * See asig_mixer for the signal generation or processing behavior.
 *
 * Independently scheduled output view; keep the producer alive until destruction.
 */
typedef struct
{
    asig_output output; /**< Owned audio view, arithmetic and scheduling. */
} asig_mixer_voice;

/**
 * @brief Initialize an inactive view without registering or advancing its producer.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param producer Initialized producer, borrowed for the view lifetime; configuration is inherited.
 * @param channel Zero-based component index below the producer output count.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failed edits preserve existing state.
 */
asig_status asig_mixer_voice_init(
    asig_mixer_voice * self,
    const asig_mixer * producer,
    size_t channel,
    const asig_allocator * allocator
);

/**
 * @brief Copy the current component and apply output arithmetic without allocating.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 */
void asig_mixer_voice_process(asig_mixer_voice * self);

/**
 * @brief Unregister and release only the view storage.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_mixer_voice_destroy(asig_mixer_voice * self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_MIXER_VOICE_H
