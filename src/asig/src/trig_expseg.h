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

/** @file trig_expseg.h
 * @brief Native TrigExpseg processing and ownership.
 */
#ifndef ASIG_TRIG_EXPSEG_H
#define ASIG_TRIG_EXPSEG_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Exponential segments trigger.
 *
 * TrigExpseg starts reading break-points exponential segments each time it receives a trigger in its
 * `input` parameter.
 *
 * Owns TrigExpseg state; borrowed stream owners must outlive connections.
 */
typedef struct asig_trig_expseg
{
    asig_object base; /**< Owned scheduling, output and arithmetic. */
    const asig_stream *input_stream; /**< Borrowed trigger/source block; owner must outlive connection. */
    double current_time; /**< Elapsed envelope time in seconds, accumulated in double precision. */
    double current_value; /**< Current envelope or portamento output, in signal units. */
    asig_sample sample_to_sec; /**< Sample-precision duration of one processing sample, in seconds. */
    double inc; /**< Exponential envelope phase increment per sample. */
    double pointer; /**< Current exponential segment phase, clamped at one when rendering. */
    asig_sample range; /**< Amplitude difference between the current segment endpoints. */
    double steps; /**< Current exponential segment duration in processing samples. */
    asig_sample *targets; /**< Active target array, aliasing the second half of the active times allocation. */
    asig_sample *times; /**< Owned active allocation containing times followed by targets, both at sample precision. */
    int which; /**< Current envelope endpoint index. */
    int flag; /**< Nonzero while the current triggered envelope is running. */
    int new_list; /**< Nonzero when prepared points will activate on the next trigger. */
    int list_size; /**< Number of active envelope points. */
    double exp; /**< Exponent latched by the last trigger. */
    double exp_tmp; /**< Pending exponent, latched on the next trigger. */
    int inverse; /**< Latched descending-curve inversion flag. */
    int inverse_tmp; /**< Pending inversion flag, zero or one. */
    asig_stream completion; /**< Stable nonscheduled zero/one output; borrowed until owner destruction. */
    asig_sample *trigs_buffer; /**< Owned raw completion block, unaffected by ordinary output arithmetic. */
    asig_sample *pending_points; /**< Prepared pending times/targets, or retired active allocation. */
    int pending_count; /**< Point count in pending storage. */
    void (*process)(struct asig_trig_expseg *self); /**< Cached scalar/audio generation kernel. */
} asig_trig_expseg;

/**
 * @brief Initialize an inactive, unregistered processor with default controls.
 * Defaults: no points, exponent 10, inverse one and zero output until triggered.
 * Connect required input streams and configure required lists before processing. Serialize access with rendering.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy. Keep initialized storage stationary.
 * @param sample_rate Finite positive rate in Hz, snapshotted for processing and scheduling.
 * @param frames Positive fixed processing block length in samples.
 * @param allocator Copied callbacks or NULL for default; may point inside self. Context must outlive self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_trig_expseg_init(
    asig_trig_expseg *self,
    double sample_rate,
    int frames,
    const asig_allocator *allocator
);

/**
 * @brief Initialize from the effective server rate/block snapshot without registering the stream.
 * @param self Uninitialized or destroyed storage; failed initialization is safe to destroy.
 * @param server Initialized server whose effective configuration is copied; no ownership is taken.
 * @param allocator Copied callbacks or NULL for default; context must outlive self and may point inside self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_trig_expseg_init_from_server(
    asig_trig_expseg *self,
    const asig_server *server,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and release owned buffers; borrowed providers remain unchanged.
 * @param self Initialized, zero-initialized or destroyed object; NULL is accepted.
 */
void asig_trig_expseg_destroy(asig_trig_expseg *self);

/**
 * @brief Render one complete block and apply current output arithmetic.
 * Events are exact samples equal to one. Rendering allocates no storage. No host callback is invoked.
 * @param self Initialized object with live compatible connections; serialize edits with processing.
 */
void asig_trig_expseg_process(asig_trig_expseg *self);

/**
 * @brief Replace the input connection or scalar control without resetting history.
 * @param self Initialized processor; serialize edits with rendering.
 * @param value Ignored for a required source connection.
 * @param source Required borrowed stream with at least base.bufsize samples.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves existing state.
 */
asig_status asig_trig_expseg_set_input(asig_trig_expseg *self, double value, const asig_stream *source);

/**
 * @brief Prepare a new envelope list to activate on the next trigger.
 * @param self Initialized processor; current playback is unchanged until retrigger.
 * @param times Borrowed count finite times in seconds; first is zero and times do not decrease. Copied during the call.
 * @param targets Borrowed count finite amplitudes, copied during the call.
 * @param count At least two points, no greater than INT_MAX; combined allocation must fit size_t.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure preserves both lists.
 */
asig_status asig_trig_expseg_set_points(
    asig_trig_expseg *self,
    const asig_sample *times,
    const asig_sample *targets,
    size_t count
);

/**
 * @brief Prepare shape controls to latch on the next trigger, leaving the current segment unchanged.
 * @param self Initialized processor; serialize with rendering.
 * @param exponent Finite dimensionless power; negative values may yield infinite samples at zero phase.
 * @param inverse Zero uses the same power direction for every segment; one mirrors descending segments.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves both pending controls.
 */
asig_status asig_trig_expseg_set_shape(asig_trig_expseg *self, double exponent, int inverse);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_TRIG_EXPSEG_H
