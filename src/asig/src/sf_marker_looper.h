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

/** @file sf_marker_looper.h
 * @brief File-backed marker interval playback with stable planar channel descriptors.
 */
#ifndef ASIG_SF_MARKER_LOOPER_H
#define ASIG_SF_MARKER_LOOPER_H

#include "soundfile.h"
#include "multi_output.h"
#include "interpolation.h"
#include "random.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Soundfile player with markers looper.
 *
 * Reads audio data from an audio file using one of several available interpolation types. User can alter
 * its pitch with the `speed` control. The object takes care of sampling rate conversion to match the
 * processing sample rate setting.
 *
 * The reading pointer loops a specific marker (from the markers chunk in the header of the AIFF or WAVE
 * file) until it received a new integer in the `mark` control.
 *
 * Keep initialized storage stationary and serialize rendering, preparation, edits and destruction.
 * Sources/RNG words are borrowed and their owners outlive connections. Register the producer once,
 * before channel views; raw output descriptors are stable and are not separately scheduled.
 * Call prepare outside rendering before a block whose live speed may require a larger window.
 * Processing allocates no asig storage or host callbacks, but backend disk operations may block
 * or allocate internally. Stop/play retains region, pointer and lookahead history. Zero speed
 * emits silence and clears direction; restart/reversal follows the current prepared interval rules.
 * Missing cues select the whole file. Duplicate/boundary cues are removed; unordered/outside cues fail.
 *
 * Owned marker player with copied cues, disk file and prepared workspace.
 */
typedef struct asig_sf_marker_looper
{
    asig_multi_output base; /**< Owned planar raw outputs and producer scheduling. */
    asig_soundfile file; /**< Owned open reader; file operations can block. */
    double speed; /**< Scalar speed before block-rate sample conversion. */
    const asig_stream *speed_stream; /**< Borrowed speed control sampled at index zero. */
    int interp; /**< Normalized interpolation mode 1-4. */
    asig_interpolation_fn interpolate; /**< Cached interpolation callback. */
    int64_t snd_size; /**< Original file frame count. */
    int snd_chnls; /**< File channels and fixed raw output count. */
    int snd_sr; /**< File sample rate in Hz. */
    int last_dir; /**< Last nonzero direction, or zero after zero-speed silence. */
    asig_sample sr_scale; /**< File/processing rate ratio at sample precision. */
    asig_sample start_pos; /**< Current interval start, or -1 before its first selection. */
    asig_sample end_pos; /**< Current interval end, direction dependent. */
    asig_sample next_start_pos; /**< Prepared following interval start. */
    asig_sample next_end_pos; /**< Prepared following interval end. */
    double pointer_pos; /**< Current source-frame playback position. */
    asig_sample *markers; /**< Owned interval endpoints, including zero and final file frame. */
    int markers_size; /**< Positive interval count; markers contains one extra endpoint. */
    asig_sample *workspace; /**< Owned combined read, planar and temporary workspace. */
    asig_sample *buffer; /**< View of interleaved read workspace. */
    asig_sample *planar; /**< View of guarded planar read workspace. */
    asig_sample *temporary; /**< View of temporary seam-read workspace. */
    int64_t capacity; /**< Prepared read-window length in frames. */
    int64_t read_position; /**< Virtual source cursor used to zero-pad reads before frame zero. */
    asig_status last_status; /**< Last preparation or processing result. */
    double mark; /**< Scalar mark index before integer conversion. */
    const asig_stream *mark_stream; /**< Borrowed mark control sampled only at interval selection. */
    int old_mark; /**< Most recently selected forward-oriented mark index. */
} asig_sf_marker_looper;

/**
 * @brief Prepare the current block-rate speed window outside rendering; failure preserves previous storage.
 * @param self Initialized stationary object; serialize edits and processing and retain all borrowed providers.
 * @return ASIG_OK or argument/allocation/I/O/backend status; failed explicit edits preserve prior settings. Processing failure zeros outputs.
 */
asig_status asig_sf_marker_looper_prepare(asig_sf_marker_looper *self);

/**
 * @brief Render one complete block with prepared storage; disk operations may block.
 * @param self Initialized stationary object; serialize edits and processing and retain all borrowed providers.
 * @return ASIG_OK or argument/allocation/I/O/backend status; failed explicit edits preserve prior settings. Processing failure zeros outputs.
 */
asig_status asig_sf_marker_looper_process(asig_sf_marker_looper *self);

/**
 * @brief Open the file, import cues and allocate inactive/unregistered output and default-speed workspace.
 * @param self Uninitialized or destroyed storage; any failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; channel/frame and workspace products must fit validated bounds.
 * @param path Readable seekable UTF-8 soundfile path; consumed during initialization and need not outlive the call.
 * @param allocator Callbacks to copy, or NULL for defaults; context remains host-owned and outlives self.
 * @return ASIG_OK or argument/allocation/I/O/backend status; failed explicit edits preserve prior settings. Processing failure zeros outputs.
 */
asig_status asig_sf_marker_looper_init(
    asig_sf_marker_looper *self,
    double sample_rate,
    int frames,
    const char *path,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from effective server configuration without registering the producer.
 * @param self Uninitialized or destroyed storage; any failure leaves it safe to destroy.
 * @param server Initialized server whose effective rate/block length are copied; NULL fails.
 * @param path Readable seekable UTF-8 soundfile path; consumed during initialization and need not outlive the call.
 * @param allocator Callbacks to copy, or NULL for defaults; context remains host-owned and outlives self.
 * @return ASIG_OK or argument/allocation/I/O/backend status; failed explicit edits preserve prior settings. Processing failure zeros outputs.
 */
asig_status asig_sf_marker_looper_init_from_server(
    asig_sf_marker_looper *self,
    const asig_server *server,
    const char *path,
    const asig_allocator *allocator
);

/**
 * @brief Connect speed or prepare a finite scalar speed without resetting playback history.
 * @param self Initialized stationary object; serialize edits and processing and retain all borrowed providers.
 * @param value Finite scalar speed multiplier, converted to sample precision; zero is silent and negative reverses.
 * @param source Optional borrowed first-sample-per-block control with at least base.bufsize readable samples; NULL uses the scalar.
 * @return ASIG_OK or argument/allocation/I/O/backend status; failed explicit edits preserve prior settings. Processing failure zeros outputs.
 */
asig_status asig_sf_marker_looper_set_speed(asig_sf_marker_looper *self, double value, const asig_stream *source);

/**
 * @brief Replace interpolation without resetting playback history.
 * @param self Initialized stationary object; serialize edits and processing and retain all borrowed providers.
 * @param mode Interpolation 0 aliases 2 linear, 1 hold, 3 cosine, 4 cubic; other values fail.
 * @return ASIG_OK or argument/allocation/I/O/backend status; failed explicit edits preserve prior settings. Processing failure zeros outputs.
 */
asig_status asig_sf_marker_looper_set_interp(asig_sf_marker_looper *self, int mode);

/**
 * @brief Unregister, close and release owned storage after borrowers disconnect.
 * @param self Initialized, zeroed or destroyed storage, or NULL; disconnect channel consumers first.
 */
void asig_sf_marker_looper_destroy(asig_sf_marker_looper *self);

/**
 * @brief Connect a block-rate marker index without resetting the current or following interval.
 * @param self Initialized stationary object; serialize edits and processing and retain all borrowed providers.
 * @param value Finite marker index, truncated at selection time; out-of-range indices select the midpoint interval.
 * @param source Optional borrowed first-sample-per-block control with at least base.bufsize readable samples; NULL uses the scalar.
 * @return ASIG_OK or argument/allocation/I/O/backend status; failed explicit edits preserve prior settings. Processing failure zeros outputs.
 */
asig_status asig_sf_marker_looper_set_mark(asig_sf_marker_looper *self, double value, const asig_stream *source);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_SF_MARKER_LOOPER_H
