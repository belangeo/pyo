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

/** @file vbap.h
 * @brief Float-precision 2D/3D vector-base amplitude panning and speaker geometry.
 */
#ifndef ASIG_VBAP_H
#define ASIG_VBAP_H

#include "allocator.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Maximum physical output index and number of configured speakers. */
#define ASIG_VBAP_MAX_SPEAKERS 256

/** @brief Cartesian loudspeaker direction. */
typedef struct
{
    float x; /**< Front axis coordinate. */
    float y; /**< Left axis coordinate. */
    float z; /**< Up axis coordinate. */
} asig_vbap_cartesian;

/** @brief Angular direction in degrees, except internal 2D sorting workspace. */
typedef struct
{
    float azi; /**< Azimuth in degrees. */
    float ele; /**< Elevation in degrees. */
    float length; /**< Direction length, normally one. */
} asig_vbap_angular;

/** @brief Prepared pair/triplet inverse matrix and mutable gain-selection workspace. */
typedef struct
{
    int ls_nos[3]; /**< One-based physical output indices; first two used in 2D. */
    float inv_mx[9]; /**< Row-major inverse matrix; first four entries used in 2D. */
    float set_gains[3]; /**< Temporary unnormalized gains. */
    float smallest_wt; /**< Smallest temporary gain. */
    int neg_g_am; /**< Number of temporary gains below the negative tolerance. */
} asig_vbap_set;

/** @brief One loudspeaker's angular and Cartesian directions. */
typedef struct
{
    asig_vbap_cartesian coords; /**< Unit Cartesian direction. */
    asig_vbap_angular angles; /**< Angular direction. */
} asig_vbap_speaker;

/**
 * @brief Prepared speaker layout and float-precision gain state.
 * Keep initialized storage stationary; serialize initialization, rendering, cloning and destruction.
 * Small layouts store up to eight sets inline. Larger layouts own allocator-backed set storage.
 * Rendering computes gains only: hosts apply them to audio and optionally smooth with y.
 * Construction prepares all geometry outside rendering; gain calculations allocate no memory.
 */
typedef struct
{
    int out_patches[ASIG_VBAP_MAX_SPEAKERS]; /**< One-based mapping for each configured speaker. */
    float gains[ASIG_VBAP_MAX_SPEAKERS]; /**< Unsmoothed gains, indexed by physical output minus one. */
    float y[ASIG_VBAP_MAX_SPEAKERS]; /**< Host-owned smoothing history, initially zero. */
    int dimension; /**< Two for horizontal pairs or three for spatial triplets. */
    asig_vbap_set *ls_sets; /**< Stable mutable prepared sets owned by this object. */
    int ls_out; /**< Configured speaker count. */
    int ls_am; /**< Number of physical output slots. */
    int ls_set_am; /**< Number of prepared pairs or triplets. */
    asig_vbap_angular ang_dir; /**< Last source direction in degrees. */
    asig_vbap_cartesian cart_dir; /**< Last source Cartesian direction. */
    asig_vbap_cartesian spread_base; /**< Scalar-spread workspace. */
    asig_vbap_set triplets[8]; /**< Inline storage for up to eight prepared sets. */
    asig_vbap_set *owned_sets; /**< Larger owned set allocation or NULL. */
    asig_allocator allocator; /**< Copied allocator; context remains host-owned. */
} asig_vbap;

/**
 * @brief Prepare an owned configurable layout with identity output mapping.
 * @param self Uninitialized or destroyed stationary storage; failure is safe to destroy.
 * @param dimension Two for horizontal pairs or three for spatial triplets.
 * @param count Speaker count, 2..256 for 2D or 3..256 for 3D.
 * @param azimuth Borrowed finite angle array in degrees, copied/prepared during this call.
 * @param elevation Borrowed finite angle array in degrees, or NULL for zero elevation.
 * @param triplets Optional zero-based explicit 3D triplets; NULL selects automatic geometry.
 * @param triplet_count Positive triplet count when triplets is non-NULL, otherwise zero.
 * @param allocator Copied callbacks or NULL for defaults; retain context until destruction.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid/degenerate geometry, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_vbap_init(
    asig_vbap *self,
    int dimension,
    int count,
    const float *azimuth,
    const float *elevation,
    const int (*triplets)[3],
    size_t triplet_count,
    const asig_allocator *allocator
);

/**
 * @brief Copy prepared inverse matrices and output indices, clearing gain histories.
 * @param self Uninitialized or destroyed stationary storage; failure is safe to destroy.
 * @param dimension Two or three.
 * @param output_count Positive physical output count no greater than 256.
 * @param sets Borrowed finite matrices with valid one-based indices; copied before return.
 * @param count Positive representable number of sets; up to eight requires no allocation.
 * @param allocator Copied callbacks or NULL for defaults; retain context until destruction.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid/degenerate geometry, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_vbap_init_prepared(
    asig_vbap *self,
    int dimension,
    int output_count,
    const asig_vbap_set *sets,
    size_t count,
    const asig_allocator *allocator
);

/**
 * @brief Read a 3D layout text file and prepare geometry outside rendering.
 * @param self Uninitialized or destroyed stationary storage; failure is safe to destroy.
 * @param filename Borrowed path: speaker-count line followed by count azimuth/elevation lines in degrees.
 * @param allocator Copied callbacks or NULL for defaults; retain context until destruction.
 * @return ASIG_OK, ASIG_IO_ERROR, ASIG_MALFORMED_FILE, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_vbap_init_from_file(asig_vbap *self, const char *filename, const asig_allocator *allocator);

/**
 * @brief Copy layout, gains and smoothing histories into independent owned storage.
 * @param self Uninitialized or destroyed stationary storage; failure is safe to destroy.
 * @param source Initialized borrowed source distinct from self; unchanged by this call.
 * @param allocator Copied callbacks or NULL for defaults; retain context until destruction.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid/degenerate geometry, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_vbap_clone(asig_vbap *self, const asig_vbap *source, const asig_allocator *allocator);

/**
 * @brief Replace the initial identity mapping with a physical output map.
 * Successful remapping clears gains and smoothing histories; call once per initialization.
 * @param self Initialized object still using identity mapping; serialize with rendering.
 * @param patches Borrowed array of ls_out distinct one-based physical output indices.
 * @param output_count Positive physical output count no greater than 256 and covering every patch.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves mapping and gains.
 */
asig_status asig_vbap_map_outputs(asig_vbap *self, const int *patches, int output_count);

/**
 * @brief Compute gains without allocation.
 * Preserves host smoothing histories. Unspread gains retain the original unnormalized VBAP amplitudes.
 * @param self Initialized object with prepared sets; serialize access.
 * @param azimuth Source azimuth in degrees; nonfinite values use zero.
 * @param elevation Source elevation in degrees; nonfinite values use zero.
 * @param spread Angular spread in degrees, clipped to [0,100]; nonfinite uses zero.
 */
void asig_vbap_compute(asig_vbap *self, float azimuth, float elevation, float spread);

/**
 * @brief Compute gains without allocation.
 * Preserves host smoothing histories. Unspread gains retain the original unnormalized VBAP amplitudes.
 * @param self Initialized object with prepared sets; serialize access.
 * @param azimuth Source azimuth in degrees; nonfinite values use zero.
 * @param elevation Source elevation in degrees; nonfinite values use zero.
 * @param azimuth_span Horizontal spread fraction, clipped to [0,1]; nonfinite uses zero.
 * @param elevation_span Vertical spread fraction, clipped to [0,1]; nonfinite uses zero.
 */
void asig_vbap_compute_spans(
    asig_vbap *self,
    float azimuth,
    float elevation,
    float azimuth_span,
    float elevation_span
);

/**
 * @brief Compute gains without allocation with Cartesian Y/Z axes exchanged.
 * Preserves host smoothing histories. Unspread gains retain the original unnormalized VBAP amplitudes.
 * @param self Initialized object with prepared sets; serialize access.
 * @param azimuth Source azimuth in degrees; nonfinite values use zero.
 * @param elevation Source elevation in degrees; nonfinite values use zero.
 * @param spread Angular spread in degrees, clipped to [0,100]; nonfinite uses zero.
 */
void asig_vbap_compute_flipped(asig_vbap *self, float azimuth, float elevation, float spread);

/**
 * @brief Compute gains without allocation with Cartesian Y/Z axes exchanged.
 * Preserves host smoothing histories. Unspread gains retain the original unnormalized VBAP amplitudes.
 * @param self Initialized object with prepared sets; serialize access.
 * @param azimuth Source azimuth in degrees; nonfinite values use zero.
 * @param elevation Source elevation in degrees; nonfinite values use zero.
 * @param azimuth_span Horizontal spread fraction, clipped to [0,1]; nonfinite uses zero.
 * @param elevation_span Vertical spread fraction, clipped to [0,1]; nonfinite uses zero.
 */
void asig_vbap_compute_spans_flipped(
    asig_vbap *self,
    float azimuth,
    float elevation,
    float azimuth_span,
    float elevation_span
);

/**
 * @brief Copy current one-based physical output triplets without allocating.
 * @param self Initialized layout.
 * @param triplets Caller-owned array of at least ls_set_am rows; third index is zero for 2D pairs.
 * @param capacity Available row count.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; invalid capacity writes nothing.
 */
asig_status asig_vbap_get_triplets(const asig_vbap *self, int (*triplets)[3], size_t capacity);

/**
 * @brief Release owned prepared matrices and clear all state.
 * @param self Initialized, zero-initialized or destroyed storage; NULL is accepted.
 */
void asig_vbap_destroy(asig_vbap *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_VBAP_H
