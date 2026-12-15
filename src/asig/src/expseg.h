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

/** @file expseg.h
 * @brief Exponential breakpoint envelope with deferred point and curve updates.
 */
#ifndef ASIG_EXPSEG_H
#define ASIG_EXPSEG_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Draw a series of exponential segments between specified break-points.
 *
 * The host starts the envelope; initialization does not start it.
 *
 * Keep initialized objects at stable addresses and serialize all processing, edits and destruction.
 * Point times/targets and interpolation arithmetic remain double precision in both sample builds.
 *
 * Owned breakpoint envelope, point arrays and deferred replacement storage.
 */
typedef struct
{
    asig_object base; /**< @brief Owned output, arithmetic and scheduling. */
    double current_time; /**< @brief Current envelope time in seconds. */
    double current_value; /**< @brief Current unscaled envelope amplitude, initially zero. */
    double sample_to_sec; /**< @brief Fixed duration of one sample in seconds. */
    double inc; /**< @brief Current segment pointer increment per sample. */
    double pointer; /**< @brief Current normalized segment position. */
    double range; /**< @brief Current target amplitude difference. */
    double steps; /**< @brief Current segment duration in samples. */
    double *targets; /**< @brief Owned active target amplitudes, containing point_count doubles. */
    double *times; /**< @brief Owned active times in seconds, containing point_count doubles. */
    double *pending_targets; /**< @brief Owned pending or retired amplitudes; never freed while processing. */
    double *pending_times; /**< @brief Owned pending or retired times; never freed while processing. */
    int pending_count; /**< @brief Number of points in pending or retired arrays. */
    int which; /**< @brief Current target index. */
    int flag; /**< @brief Envelope advancement flag, independent of stream activity. */
    int new_list; /**< @brief Initial or pending points need adoption; hosts can refresh initial points on play. */
    int loop; /**< @brief Only exactly one enables looping; edits affect the next completion immediately. */
    int point_count; /**< @brief Positive count of active points. */
    double exp; /**< @brief Active exponent, latched during reinitialization. */
    double exp_tmp; /**< @brief Configured exponent, initially 10; edits await reinitialization. */
    int inverse; /**< @brief Active falling-segment inversion selection. */
    int inverse_tmp; /**< @brief Configured inversion, initially one; edits await reinitialization. */
    int ok_to_pause; /**< @brief Pause toggling is enabled between play and completion or explicit stop. */
} asig_expseg;

/** @brief Initialize inactive, unregistered storage and copy an initial set of breakpoint arrays.
 * Defaults are exponent 10 and inverse 1; loop is supplied by the caller.
 * Envelope time/value and advancement start at zero.
 * The first point time must be at most zero to avoid the legacy negative segment-index path. Later point
 * times may be equal, descending or nonfinite; their defined floating-point behavior is preserved.
 * @param self Fresh or destroyed storage; failure leaves it safe to destroy.
 * @param sample_rate Finite positive rate in Hz whose reciprocal is finite.
 * @param frames Positive block length in samples; allocation products must fit size_t.
 * @param times Borrowed array of count double times in seconds, copied during this call.
 * @param targets Borrowed array of count double amplitudes, copied during this call.
 * @param count Number of points, in [1, INT_MAX]; both arrays must contain at least count values.
 * @param loop Any int; exactly one enables looping.
 * @param init_to_first_value Nonzero fills initial output with the first amplitude; current_value remains zero.
 * @param allocator Copied callbacks, or NULL for defaults; context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_expseg_init(
    asig_expseg *self,
    double sample_rate,
    int frames,
    const double *times,
    const double *targets,
    int count,
    int loop,
    int init_to_first_value,
    const asig_allocator *allocator
);

/** @brief Initialize with a snapshot of effective server configuration without registration.
 * Defaults, ownership and failure behavior match the explicit initializer.
 * @param self Fresh or destroyed storage.
 * @param server Initialized server with valid effective configuration; borrowed only for this call.
 * @param times Borrowed count-element time array in seconds; first time must be at most zero.
 * @param targets Borrowed count-element amplitude array.
 * @param count Number of points, in [1, INT_MAX].
 * @param loop Any int; exactly one enables looping.
 * @param init_to_first_value Nonzero fills initial output with the first amplitude without changing current_value.
 * @param allocator Copied callbacks, or NULL for defaults; context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_expseg_init_from_server(
    asig_expseg *self,
    const asig_server *server,
    const double *times,
    const double *targets,
    int count,
    int loop,
    int init_to_first_value,
    const asig_allocator *allocator
);

/** @brief Unregister, free output and both active/pending point sets and zero state.
 * @param self Initialized, zeroed or failed-initialization state; NULL is accepted. Disconnect users first.
 * Repeated destruction is safe.
 */
void asig_expseg_destroy(asig_expseg *self);

/** @brief Copy a deferred replacement point set transactionally without changing active interpolation.
 * Allocates two arrays now; adoption occurs on play, reinitialization or a loop boundary. Old arrays are
 * retained in the inactive slot until the next setter or destruction, so processing allocates and frees no
 * memory. Replacing an already-pending set discards the older pending set after both copies succeed.
 * @param self Initialized envelope.
 * @param times Borrowed count-element time array in seconds; first time must be at most zero.
 * @param targets Borrowed count-element amplitude array. Nonfinite amplitudes retain IEEE behavior.
 * @param count Number of points, in [1, INT_MAX]; both arrays must contain at least count elements.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure preserves all existing state.
 */
asig_status asig_expseg_set_points(asig_expseg *self, const double *times, const double *targets, int count);

/** @brief Adopt pending points, latch curve settings and restart the envelope at time zero.
 * Sets current_value to the first target, index and pointer to zero, and enables advancement and pause.
 * Does not change scheduling, arithmetic, output samples, range, increment or segment-step storage.
 * @param self Initialized envelope.
 */
void asig_expseg_restart(asig_expseg *self);

/** @brief Restart the envelope and enable immediate processing without output routing.
 * @param self Initialized envelope. Register its stream with a server for automatic processing.
 */
void asig_expseg_play(asig_expseg *self);

/** @brief Disable pause eligibility without changing scheduling or interpolation state.
 * Hosts can call this before applying shared delayed-stop scheduling.
 * @param self Initialized envelope.
 */
void asig_expseg_prepare_stop(asig_expseg *self);

/** @brief Disable scheduling and pause eligibility, clearing output while retaining interpolation state.
 * @param self Initialized envelope. Shared stop preserves scheduling counters and pending delayed activation.
 */
void asig_expseg_stop(asig_expseg *self);

/** @brief Toggle envelope advancement when pause is currently permitted; scheduling is unchanged.
 * A paused envelope repeats current_value. Completion and explicit stop disable further toggling until play.
 * @param self Initialized envelope.
 */
void asig_expseg_pause(asig_expseg *self);

/** @brief Set current_value and every output sample to zero without resetting interpolation or scheduling.
 * @param self Initialized envelope.
 */
void asig_expseg_clear(asig_expseg *self);

/** @brief Set looping immediately without restarting the envelope.
 * @param self Initialized envelope.
 * @param enabled Any int; exactly one loops, every other value completes and holds the final target.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT if self is not initialized.
 */
asig_status asig_expseg_set_loop(asig_expseg *self, int enabled);

/** @brief Store an exponent for the next reinitialization without changing the active curve.
 * @param self Initialized envelope.
 * @param exponent Any double, including nonfinite values; pow preserves the legacy IEEE results.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT if self is not initialized.
 */
asig_status asig_expseg_set_exp(asig_expseg *self, double exponent);

/** @brief Store falling-segment inversion for the next reinitialization.
 * @param self Initialized envelope.
 * @param enabled Any int; exactly one applies the inverse curve to descending amplitude segments.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT if self is not initialized.
 */
asig_status asig_expseg_set_inverse(asig_expseg *self, int enabled);

/** @brief Generate one block and apply shared arithmetic without allocating or freeing memory.
 * Processes at most one point boundary per sample; loop/completion samples skip the clock increment and
 * retain the original endpoint timing. A completed envelope holds its final amplitude while scheduled.
 * @param self Initialized envelope; serialize processing and edits.
 */
void asig_expseg_process(asig_expseg *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_EXPSEG_H
