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

/** @file logi_map.h
 * @brief LogiMap native generator.
 */
#ifndef ASIG_LOGI_MAP_H
#define ASIG_LOGI_MAP_H

#include "object.h"
#include "server.h"
#include "random.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Random generator based on the logistic map.
 *
 * The logistic equation (sometimes called the Verhulst model or logistic growth curve) is a model of
 * population growth first published by Pierre Verhulst (1845, 1847). The logistic map is a discrete
 * quadratic recurrence equation derived from the logistic equation that can be effectively used as a
 * number generator that exhibit chaotic behavior. This object uses the following equation:
 *
 * @code{.unparsed}
 * x[n] = (r + 3) * x[n-1] * (1.0 - x[n-1])
 * @endcode
 *
 * where 'r' is the randomization factor between 0 and 1.
 *
 * Keep initialized storage stationary and serialize rendering, edits and shared RNG access.
 * Initialization leaves the stream inactive and unregistered. Processing allocates nothing and
 * calls no host code. Connected source/RNG owners must outlive their connections; stop/play retains
 * generator history until explicitly reset. Hosts pair play with reset to restore the initial map value.
 *
 * LogiMap with owned output/state and borrowed live audio controls.
 */
typedef struct asig_logi_map
{
    asig_object base; /**< Owned audio buffer, arithmetic and scheduler. */
    double chaos; /**< Scalar parameter before sample conversion. */
    const asig_stream *chaos_stream; /**< Borrowed optional audio control. */
    double freq; /**< Scalar parameter before sample conversion. */
    const asig_stream *freq_stream; /**< Borrowed optional audio control. */
    asig_sample init; /**< Initial map value restored by reset. */
    asig_sample value; /**< Current held value or interpolation target. */
    asig_sample time; /**< Polling phase, advanced before checking for one wrap per sample. */
    void (*process)(struct asig_logi_map *self); /**< Cached scalar/audio generation kernel. */
} asig_logi_map;

/**
 * @brief Initialize fixed-rate audio state and default controls; failure leaves storage safe to destroy.
 * Defaults: chaos=0.6, freq=1.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive sample rate in Hz.
 * @param frames Positive block length in samples.
 * @param initial Finite initial map value; values <=0 become .001 and >=1 become .999.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY. Failed initialization consumes no shared RNG words.
 */
asig_status asig_logi_map_init(
    asig_logi_map *self,
    double sample_rate,
    int frames,
    double initial,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from the effective server rate/block snapshot without registering the object.
 * @param self Uninitialized or destroyed storage; failure leaves it safe to destroy. Keep initialized storage stationary.
 * @param server Initialized server whose effective rate and block size are copied.
 * @param initial Finite initial map value; values <=0 become .001 and >=1 become .999.
 * @param allocator Callbacks to copy, or NULL for standard allocation; allocator context remains host-owned.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY. Failed initialization consumes no shared RNG words.
 */
asig_status asig_logi_map_init_from_server(
    asig_logi_map *self,
    const asig_server *server,
    double initial,
    const asig_allocator *allocator
);

/**
 * @brief Generate a block and apply configured arithmetic without allocation or host callbacks.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 */
void asig_logi_map_process(asig_logi_map *self);

/**
 * @brief Unregister and release owned buffers after consumers disconnect.
 * @param self Initialized, zeroed or destroyed storage; NULL/repeated calls are accepted.
 */
void asig_logi_map_destroy(asig_logi_map *self);

/**
 * @brief Select scalar or sample-rate control without resetting generator history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param value Logistic-map parameter; <=0 uses .001, >=1 uses .999 during generation. Finite sample-representable scalar, used only when source is NULL.
 * @param source Optional borrowed readable audio control of at least base.bufsize samples; keep provider alive until disconnected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous settings and RNG state.
 */
asig_status asig_logi_map_set_chaos(asig_logi_map *self, double value, const asig_stream *source);

/**
 * @brief Select scalar or sample-rate control without resetting generator history.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 * @param value Polling frequency in Hz; one wrap/update at most per sample, including rates above sample_rate. Finite sample-representable scalar, used only when source is NULL.
 * @param source Optional borrowed readable audio control of at least base.bufsize samples; keep provider alive until disconnected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous settings and RNG state.
 */
asig_status asig_logi_map_set_freq(asig_logi_map *self, double value, const asig_stream *source);

/**
 * @brief Restore the initial map value, preserving the current polling phase.
 * @param self Initialized object; serialize calls with graph edits and retain all connected providers.
 */
void asig_logi_map_reset(asig_logi_map *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_LOGI_MAP_H
