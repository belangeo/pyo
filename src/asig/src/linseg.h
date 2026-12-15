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

/** @file linseg.h
 * @brief Linear breakpoint envelope with prepared point snapshots and deferred replacement.
 */

#ifndef ASIG_LINSEG_H
#define ASIG_LINSEG_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Linear-segment generator with owned point snapshots, output and scheduling stream.
 * Keep initialized storage at a stable address and serialize processing, setters and destruction.
 * Point arrays are copied; arithmetic control streams connected through base remain borrowed.
 * Use base for output arithmetic and stream scheduling. Direct process calls ignore stream activity.
 */
typedef struct asig_linseg asig_linseg;

/**
 * @brief Draw a series of line segments between specified break-points.
 *
 * The host starts the envelope; initialization does not start it.
 *
 * Public generator state; replace points and update controls through the documented functions.
 */
struct asig_linseg
{
    asig_object base; /**< Owned output, stream, fixed processing configuration and arithmetic. */
    double current_time; /**< Elapsed envelope time in seconds, initially zero. */
    double current_value; /**< Current double-precision envelope value, initially zero. */
    double sample_to_sec; /**< Fixed reciprocal sampling rate in seconds per sample. */
    double increment; /**< Current double-precision per-sample value increment, retained on restart. */
    double *storage; /**< Owned active times followed by active targets. */
    double *times; /**< Active point times in seconds, borrowed from storage. */
    double *targets; /**< Active point values, borrowed from storage. */
    double *pending_storage; /**< Owned pending snapshot or retired storage retained after point adoption. */
    double *pending_times; /**< Pending times, borrowed from pending_storage when new_list is nonzero. */
    double *pending_targets; /**< Pending values, borrowed from pending_storage when new_list is nonzero. */
    int pending_count; /**< Pending point count, or zero when no replacement snapshot is awaiting adoption. */
    int point_count; /**< Positive number of active points. */
    int which; /**< Next point boundary index while running; point_count after nonlooping completion. */
    int flag; /**< Envelope advancement flag, initially zero; pause toggles it when permitted. */
    int new_list; /**< Nonzero until pending points are adopted or the initial snapshot is restarted. */
    int loop; /**< Only the value 1 enables looping; all other integer values complete without looping. */
    int ok_to_pause; /**< Nonzero while pause toggling is permitted, cleared by completion and explicit stop. */
};

/**
 * @brief Allocate inactive, unregistered output and copy an initial breakpoint snapshot.
 * @param self Uninitialized storage; destroy before reinitializing. Failure leaves it safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive block size in samples.
 * @param times Array of count double-precision point times in seconds, copied before returning.
 * @param targets Array of count double-precision point values, copied before returning.
 * Nonfinite values and negative, equal or decreasing times retain their original comparison and arithmetic
 * behavior. At most one point boundary is advanced per sample; no sorting or normalization is performed.
 * @param count Positive point count whose copied storage dimensions fit size_t.
 * @param loop Only 1 enables looping; other integer values select nonlooping completion.
 * @param init_to_first_value Any nonzero value fills the initial output buffer from targets[0], without
 * applying arithmetic or changing current_value. Zero leaves initial output silent. Processing starts only
 * after scheduling; call restart or play first to start envelope advancement.
 * @param allocator Copied callbacks or NULL for defaults; its context must outlive this generator.
 * @retval ASIG_OK Output and point storage were prepared.
 * @retval ASIG_INVALID_ARGUMENT Invalid storage, dimensions, arrays, processing configuration or allocator.
 * @retval ASIG_OUT_OF_MEMORY An allocation failed; owned storage was released.
 */
asig_status asig_linseg_init(
    asig_linseg *self,
    double sample_rate,
    int frames,
    const double *times,
    const double *targets,
    int count,
    int loop,
    int init_to_first_value,
    const asig_allocator *allocator
);

/**
 * @brief Snapshot a server's effective rate and block size without registering the generator.
 * @param self Uninitialized storage, safe to destroy on failure; destroy before reinitializing.
 * @param server Initialized server; later configuration changes do not reconfigure this generator.
 * @param times Copied array of count point times in seconds, with no ordering or finiteness restriction.
 * @param targets Copied array of count point values, with no finiteness restriction.
 * @param count Positive point count with representable copied storage dimensions.
 * @param loop Only 1 enables looping; other integers select nonlooping completion.
 * @param init_to_first_value Nonzero fills initial output from targets[0]; zero leaves it silent.
 * @param allocator Copied allocator or NULL for defaults; its context must outlive this generator.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY, as for the explicit initializer.
 */
asig_status asig_linseg_init_from_server(
    asig_linseg *self,
    const asig_server *server,
    const double *times,
    const double *targets,
    int count,
    int loop,
    int init_to_first_value,
    const asig_allocator *allocator
);

/**
 * @brief Prepare a replacement snapshot without changing the currently running envelope.
 * @param self Initialized generator.
 * @param times Array of count point times in seconds, copied before returning.
 * @param targets Array of count point values, copied before returning.
 * @param count Positive count with representable storage dimensions. Times and values retain all original
 * comparison and arithmetic behavior, including nonfinite values and nonincreasing times.
 * Replaces any earlier pending snapshot. Adoption occurs at the next restart/play or loop boundary.
 * This control-side operation may allocate and free memory; processing-time adoption does neither.
 * @retval ASIG_OK A complete replacement was prepared; source arrays can be released immediately.
 * @retval ASIG_INVALID_ARGUMENT Invalid storage, arrays or dimensions; previous snapshots remain unchanged.
 * @retval ASIG_OUT_OF_MEMORY Preparation failed; previous snapshots and playback state remain unchanged.
 */
asig_status asig_linseg_set_points(asig_linseg *self, const double *times, const double *targets, int count);

/**
 * @brief Adopt pending points and reset time, current value and point index without changing scheduling.
 * @param self Initialized generator, or NULL. Sets current_value to targets[0], enables advancement and pause,
 * and retains increment, current output and arithmetic. Old point storage is retained until a later control
 * operation or destruction, so this function is safe to call at a processing-time loop boundary.
 */
void asig_linseg_restart(asig_linseg *self);

/**
 * @brief Restart the envelope and enable immediate processing without output routing.
 * @param self Initialized generator, or NULL. Requires server registration for automatic processing.
 * Restart semantics match asig_linseg_restart; the base object's scheduling counters are preserved.
 */
void asig_linseg_play(asig_linseg *self);

/**
 * @brief Disable pause toggling while leaving all scheduling, output and envelope advancement unchanged.
 * @param self Initialized generator, or NULL. Hosts use this before scheduling a delayed stop; actual stream
 * stopping remains separate. Restart enables pause again.
 */
void asig_linseg_prepare_stop(asig_linseg *self);

/**
 * @brief Disable processing, clear output and disable pause toggling without resetting envelope history.
 * @param self Initialized generator, or NULL. Pending delay, duration and shared scheduling counter follow
 * the base object's stop semantics. Direct processing calls continue using the retained advancement flag.
 */
void asig_linseg_stop(asig_linseg *self);

/**
 * @brief Toggle envelope advancement while continuing to generate the current held value.
 * @param self Initialized generator, or NULL. Has no effect before restart or after completion/explicit stop.
 * Scheduling, elapsed time, point index, output arithmetic and pending points are preserved.
 */
void asig_linseg_pause(asig_linseg *self);

/**
 * @brief Clear the current envelope value and output without changing time, increment or scheduling.
 * @param self Initialized generator, or NULL. Pending points, point index and pause/loop flags are preserved.
 */
void asig_linseg_clear(asig_linseg *self);

/**
 * @brief Select looping behavior without restarting the current envelope.
 * @param self Initialized generator.
 * @param value Only 1 enables looping; all other integer values disable it.
 * @return ASIG_OK on success; ASIG_INVALID_ARGUMENT for invalid storage preserves the previous selection.
 */
asig_status asig_linseg_set_loop(asig_linseg *self, int value);

/**
 * @brief Generate a complete block and apply native output arithmetic without allocating or freeing memory.
 * @param self Initialized generator with valid borrowed arithmetic streams covering base.bufsize samples.
 * Output and scheduling stream are base.data and base.stream, valid until destruction. Completion holds
 * the final point value and leaves the scheduling stream active. This generator has no completion stream.
 */
void asig_linseg_process(asig_linseg *self);

/**
 * @brief Unregister, free output and all point snapshots, and clear state; repeated calls are safe.
 * @param self Initialized, zero-initialized or failed-initialization storage, or NULL. Disconnect consumers first.
 * Borrowed arithmetic sources remain owned by their caller.
 */
void asig_linseg_destroy(asig_linseg *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_LINSEG_H
