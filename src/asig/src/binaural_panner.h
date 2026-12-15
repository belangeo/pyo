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

/** @file binaural_panner.h
 * @brief Fixed sixteen-speaker float-precision gain panner for binaural rendering.
 */
#ifndef ASIG_BINAURAL_PANNER_H
#define ASIG_BINAURAL_PANNER_H

#include "vbap.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Cartesian direction shared with the general VBAP engine. */
typedef asig_vbap_cartesian asig_binaural_cartesian;

/** @brief Angular direction shared with the general VBAP engine. */
typedef asig_vbap_angular asig_binaural_angular;

/** @brief Prepared triplet shared with the general VBAP engine. */
typedef asig_vbap_set asig_binaural_triplet;

/**
 * @brief Fixed-layout initialization of the general float-precision VBAP panner.
 * Uses sixteen speakers and eight inline prepared triplets without allocation.
 * Keep initialized storage stationary and serialize all access. No destruction is required.
 */
typedef asig_vbap asig_binaural_panner;

/**
 * @brief Initialize the fixed speaker geometry and clear gains and smoothing memories.
 * @param self Non-NULL writable storage; no destruction is required and no allocation occurs.
 */
void asig_binaural_panner_init(asig_binaural_panner *self);

/**
 * @brief Compute speaker gains for a direction and angular spread without changing smoothing memories.
 * @param self Initialized panner; keep at a stable address and serialize calls.
 * @param azimuth Azimuth in degrees; nonfinite values use zero degrees.
 * @param elevation Elevation in degrees; nonfinite values use zero degrees.
 * @param azimuth_span Horizontal spread fraction, clipped to [0,1]; nonfinite values use zero.
 * @param elevation_span Vertical spread fraction, clipped to [0,1]; nonfinite values use zero.
 */
void asig_binaural_panner_compute(
    asig_binaural_panner *self,
    float azimuth,
    float elevation,
    float azimuth_span,
    float elevation_span
);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_BINAURAL_PANNER_H
