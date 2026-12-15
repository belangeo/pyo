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

/** @file looper.h
 * @brief Native Looper state, resource connections and processing.
 */
#ifndef ASIG_LOOPER_H
#define ASIG_LOOPER_H

#include "object.h"
#include "table.h"
#include "server.h"
#include "random.h"
#include "interpolation.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Crossfading looper.
 *
 * Looper reads audio from a table and plays it back in a loop with user-defined pitch, start time,
 * duration and crossfade time. The `mode` argument allows the user to choose different looping modes.
 *
 * Keep initialized storage at a stable address. Serialize processing and edits.
 * Tables include an accessible guard sample. Providers must outlive every connection.
 * Resource edits/resizes remain visible; out-of-range active grain reads return zero. Stop/play keeps history.
 *
 * Owned Looper with borrowed live tables and controls.
 */
typedef struct asig_looper
{
    asig_object base; /**< Owned scheduling, configuration and output storage. */
    void (*process)(struct asig_looper *self); /**< Cached control-rate kernel. */
    const asig_table *table; /**< Borrowed live guarded resource. */
    double pitch; /**< Scalar pitch; initial value 1.0. */
    const asig_stream *pitch_stream; /**< Optional borrowed audio control. */
    double start; /**< Scalar start; initial value 0.0. */
    const asig_stream *start_stream; /**< Optional borrowed audio control. */
    double dur; /**< Scalar dur; initial value 1.0. */
    const asig_stream *dur_stream; /**< Optional borrowed audio control. */
    double xfade; /**< Scalar xfade; initial value 20.0. */
    const asig_stream *xfade_stream; /**< Optional borrowed audio control. */
    int xfadeshape; /**< Persistent processing state. */
    int startfromloop; /**< Persistent processing state. */
    int init; /**< Persistent processing state. */
    int mode[2]; /**< Persistent processing state. */
    int tmpmode; /**< Persistent processing state. */
    int direction[2]; /**< Persistent processing state. */
    double pointer_pos[2]; /**< Persistent processing state. */
    double loop_duration; /**< Persistent processing state. */
    int current; /**< Persistent processing state. */
    int active[2]; /**< Persistent processing state. */
    long loopstart[2]; /**< Persistent processing state. */
    long loopend[2]; /**< Persistent processing state. */
    long crossfadedur[2]; /**< Persistent processing state. */
    asig_sample crossfadescaling[2]; /**< Persistent processing state. */
    long minfadepoint[2]; /**< Persistent processing state. */
    long maxfadepoint[2]; /**< Persistent processing state. */
    int interp; /**< Persistent processing state. */
    int autosmooth; /**< Persistent processing state. */
    int appendfade; /**< Persistent processing state. */
    int fadeinseconds; /**< Persistent processing state. */
    asig_sample lastpitch; /**< Persistent processing state. */
    asig_sample y1; /**< Persistent processing state. */
    asig_sample y2; /**< Persistent processing state. */
    asig_sample c1; /**< Persistent processing state. */
    const asig_sample *fader; /**< Cached immutable fade lookup. */
    asig_interpolation_fn interp_func_ptr; /**< Cached guarded interpolation. */
    asig_sample *triggers; /**< Owned loop trigger block. */
    asig_sample *time_buffer; /**< Owned normalized time block. */
    asig_sample *storage; /**< Owned trigger/time allocation. */
    asig_stream time_stream; /**< Stable borrowed-output descriptor, not separately registered. */
    asig_stream trigger_stream; /**< Stable borrowed trigger descriptor. */
} asig_looper;

/**
 * @brief Initialize inactive, unregistered Looper state with default scalar controls.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block length in samples; allocation products must fit native limits.
 * @param table Borrowed initialized guarded table, 2 through INT_MAX / 4 samples; owner must outlive connection.
 * @param mode Loop mode 0 through 3; invalid constructor values select forward mode 1.
 * @param xfadeshape Fade ID 0 linear, 1 constant power, 2 sigmoid; other values select linear.
 * @param startfromloop Nonzero starts from the loop region.
 * @param interp Interpolation ID 0 through 4; zero selects linear.
 * @param autosmooth One enables automatic low-transposition smoothing.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_looper_init(
    asig_looper *self,
    double sample_rate,
    int frames,
    const asig_table *table,
    int mode,
    int xfadeshape,
    int startfromloop,
    int interp,
    int autosmooth,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot effective server configuration without registration.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @param server Initialized server; later configuration changes do not reconfigure self.
 * @param table Borrowed initialized guarded table, 2 through INT_MAX / 4 samples; owner must outlive connection.
 * @param mode Loop mode 0 through 3; invalid constructor values select forward mode 1.
 * @param xfadeshape Fade ID 0 linear, 1 constant power, 2 sigmoid; other values select linear.
 * @param startfromloop Nonzero starts from the loop region.
 * @param interp Interpolation ID 0 through 4; zero selects linear.
 * @param autosmooth One enables automatic low-transposition smoothing.
 * @param allocator Callbacks to copy, or NULL for defaults; allocator context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure is safe to destroy.
 */
asig_status asig_looper_init_from_server(
    asig_looper *self,
    const asig_server *server,
    const asig_table *table,
    int mode,
    int xfadeshape,
    int startfromloop,
    int interp,
    int autosmooth,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and free owned state; consumers must disconnect first.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_looper_destroy(asig_looper *self);

/**
 * @brief Process one block with live resources and cached dispatch, without allocation.
 * @param self Initialized processor; hosts serialize processing, resource edits and RNG access.
 */
void asig_looper_process(asig_looper *self);

/**
 * @brief Replace a guarded resource without resetting active playback.
 * @param self Initialized processor.
 * @param table Borrowed valid guarded descriptor; its owner must outlive connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_looper_set_table(asig_looper *self, const asig_table *table);

/**
 * @brief Connect a scalar or audio control while retaining playback state.
 * Pitch is applied each sample; start, duration and crossfade latch at loop boundaries.
 * @param self Initialized processor.
 * @param value Playback ratio. Used only when source is NULL.
 * @param source Optional readable block of at least base.bufsize samples; provider must outlive connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_looper_set_pitch(asig_looper *self, double value, const asig_stream *source);

/**
 * @brief Connect a scalar or audio control while retaining playback state.
 * Pitch is applied each sample; start, duration and crossfade latch at loop boundaries.
 * @param self Initialized processor.
 * @param value Loop start in seconds. Used only when source is NULL.
 * @param source Optional readable block of at least base.bufsize samples; provider must outlive connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_looper_set_start(asig_looper *self, double value, const asig_stream *source);

/**
 * @brief Connect a scalar or audio control while retaining playback state.
 * Pitch is applied each sample; start, duration and crossfade latch at loop boundaries.
 * @param self Initialized processor.
 * @param value Grain/loop duration in seconds. Used only when source is NULL.
 * @param source Optional readable block of at least base.bufsize samples; provider must outlive connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_looper_set_dur(asig_looper *self, double value, const asig_stream *source);

/**
 * @brief Connect a scalar or audio control while retaining playback state.
 * Pitch is applied each sample; start, duration and crossfade latch at loop boundaries.
 * @param self Initialized processor.
 * @param value Crossfade percentage, or seconds when fade-in-seconds is enabled. Used only when source is NULL.
 * @param source Optional readable block of at least base.bufsize samples; provider must outlive connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves scalar, mode and source.
 */
asig_status asig_looper_set_xfade(asig_looper *self, double value, const asig_stream *source);

/**
 * @brief Configure mode without resetting active loop positions.
 * @param self Initialized processor.
 * @param value Mode/shape/flag value. Mode 0..3 and interpolation 0..4 are checked; other flags retain integer semantics.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves state.
 */
asig_status asig_looper_set_mode(asig_looper *self, int value);

/**
 * @brief Configure xfadeshape without resetting active loop positions.
 * @param self Initialized processor.
 * @param value Mode/shape/flag value. Mode 0..3 and interpolation 0..4 are checked; other flags retain integer semantics.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves state.
 */
asig_status asig_looper_set_xfadeshape(asig_looper *self, int value);

/**
 * @brief Configure startfromloop without resetting active loop positions.
 * @param self Initialized processor.
 * @param value Mode/shape/flag value. Mode 0..3 and interpolation 0..4 are checked; other flags retain integer semantics.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves state.
 */
asig_status asig_looper_set_startfromloop(asig_looper *self, int value);

/**
 * @brief Configure interp without resetting active loop positions.
 * @param self Initialized processor.
 * @param value Mode/shape/flag value. Mode 0..3 and interpolation 0..4 are checked; other flags retain integer semantics.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves state.
 */
asig_status asig_looper_set_interp(asig_looper *self, int value);

/**
 * @brief Configure autosmooth without resetting active loop positions.
 * @param self Initialized processor.
 * @param value Mode/shape/flag value. Mode 0..3 and interpolation 0..4 are checked; other flags retain integer semantics.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves state.
 */
asig_status asig_looper_set_autosmooth(asig_looper *self, int value);

/**
 * @brief Configure appendfade without resetting active loop positions.
 * @param self Initialized processor.
 * @param value Mode/shape/flag value. Mode 0..3 and interpolation 0..4 are checked; other flags retain integer semantics.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves state.
 */
asig_status asig_looper_set_appendfade(asig_looper *self, int value);

/**
 * @brief Configure fadeinseconds without resetting active loop positions.
 * @param self Initialized processor.
 * @param value Mode/shape/flag value. Mode 0..3 and interpolation 0..4 are checked; other flags retain integer semantics.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves state.
 */
asig_status asig_looper_set_fadeinseconds(asig_looper *self, int value);

/**
 * @brief Reset both loop pointers and active flags; subsequent processing initializes playback.
 * @param self Initialized processor; output, triggers and scheduling remain unchanged.
 */
void asig_looper_reset(asig_looper *self);

/**
 * @brief Begin the current voice fade at its current position.
 * @param self Initialized processor; host serializes calls with processing.
 */
void asig_looper_loopnow(asig_looper *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_LOOPER_H
