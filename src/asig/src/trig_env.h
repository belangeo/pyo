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

/** @file trig_env.h
 * @brief Table envelope retriggered by exact unit samples, with a raw completion output.
 */
#ifndef ASIG_TRIG_ENV_H
#define ASIG_TRIG_ENV_H

#include "object.h"
#include "server.h"
#include "table.h"
#include "interpolation.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Envelope reader generator.
 *
 * TrigEnv starts reading an envelope in `dur` seconds each time it receives a trigger in its `input`
 * parameter.
 *
 * Table envelope retriggered by exact unit samples, with a raw completion output. Initialized objects
 * own their buffers; do not copy or move them.
 */
typedef struct
{
    asig_object base; /**< Owned audio output, scheduling and arithmetic. */
    const asig_stream *input; /**< Borrowed exact-one trigger source. */
    const asig_table *table; /**< Borrowed guarded table descriptor. */
    const asig_stream *dur_stream; /**< Borrowed optional duration control. */
    double dur; /**< Scalar duration in seconds, narrowed when a trigger arrives. */
    asig_sample current_dur; /**< Latched duration in samples. */
    asig_sample inc; /**< Latched table step per sample. */
    double pointer_pos; /**< Reading position in table samples. */
    int active; /**< Envelope activity, independent of stream scheduling. */
    int interp; /**< Normalized interpolation mode. */
    asig_interpolation_fn interpolate; /**< Cached guarded interpolation callback. */
    asig_sample *triggers; /**< Owned raw completion block. */
    asig_stream completion; /**< Stable nonscheduled borrowed view of triggers. */
} asig_trig_env;

/**
 * @brief Initialize an inactive processor without registering it.
 * @param self Uninitialized or destroyed storage; failed initialization is safe to destroy.
 * @param sample_rate Finite positive rate in Hz.
 * @param frames Positive block length in samples.
 * @param input Borrowed initialized source with at least frames samples; kept alive while connected.
 * @param table Borrowed positive-sized initialized guarded table; descriptor and storage stay valid while connected.
 * @param allocator Copied callbacks or NULL for default allocation; context must outlive the object. May point inside
 * self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves destroyable storage.
 */
asig_status asig_trig_env_init(
    asig_trig_env *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_table *table,
    const asig_allocator *allocator
);

/**
 * @brief Initialize using the effective server configuration.
 * @param self Uninitialized or destroyed storage.
 * @param server Initialized server whose effective rate and block size are copied.
 * @param input Borrowed initialized source with at least frames samples; kept alive while connected.
 * @param table Borrowed positive-sized initialized guarded table; descriptor and storage stay valid while connected.
 * @param allocator Copied callbacks or NULL for default allocation; context must outlive the object. May point inside
 * self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; no registration is performed.
 */
asig_status asig_trig_env_init_from_server(
    asig_trig_env *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_table *table,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and free owned outputs; disconnect borrowers first.
 * @param self Initialized, zero-initialized, or destroyed storage; NULL is accepted.
 * Borrowed sources are unchanged. Repeated calls are safe.
 */
void asig_trig_env_destroy(asig_trig_env *self);

/**
 * @brief Generate one complete block without allocating.
 * @param self Initialized processor; hosts serialize processing and edits.
 * All borrowed descriptors and storage must remain alive. Applies base arithmetic. Exact ones retrigger immediately.
 * Duration is latched only on a trigger; nonpositive or nonfinite latched duration cancels. Completion follows read
 * and advance, strictly after the endpoint. A shrink past the position completes before reading.
 */
void asig_trig_env_process(asig_trig_env *self);

/**
 * @brief Start processing without routing audio; preserve playback state.
 * @param self Initialized processor; hosts serialize processing and edits.
 * Does not reset the clock or envelope position.
 */
void asig_trig_env_play(asig_trig_env *self);

/**
 * @brief Stop scheduling and clear outputs; preserve playback state.
 * @param self Initialized processor; hosts serialize processing and edits.
 * Also clears the raw completion buffer.
 */
void asig_trig_env_stop(asig_trig_env *self);

/**
 * @brief Borrow the stable scheduling and audio descriptor.
 * @param self Initialized processor; hosts serialize processing and edits.
 * @return Borrowed descriptor valid until destruction; do not free it.
 */
asig_stream *asig_trig_env_get_stream(asig_trig_env *self);

/**
 * @brief Replace the input connection or setting.
 * @param self Initialized processor; hosts serialize processing and edits.
 * @param input Initialized borrowed trigger source with at least base.bufsize samples.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous setting. Borrowers keep owners alive.
 */
asig_status asig_trig_env_set_input(asig_trig_env *self, const asig_stream *input);

/**
 * @brief Replace the table connection or setting.
 * @param self Initialized processor; hosts serialize processing and edits.
 * @param table Initialized borrowed guarded table with valid positive size. Playback step and position are retained.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous setting. Borrowers keep owners alive.
 */
asig_status asig_trig_env_set_table(asig_trig_env *self, const asig_table *table);

/**
 * @brief Replace the dur connection or setting.
 * @param self Initialized processor; hosts serialize processing and edits.
 * @param value Finite duration in seconds; nonpositive values cancel at the next trigger.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous setting. Borrowers keep owners alive.
 */
asig_status asig_trig_env_set_dur(asig_trig_env *self, double value);

/**
 * @brief Replace the dur stream connection or setting.
 * @param self Initialized processor; hosts serialize processing and edits.
 * @param source Initialized borrowed audio duration source with at least base.bufsize samples.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous setting. Borrowers keep owners alive.
 */
asig_status asig_trig_env_set_dur_stream(asig_trig_env *self, const asig_stream *source);

/**
 * @brief Replace the interp connection or setting.
 * @param self Initialized processor; hosts serialize processing and edits.
 * @param mode Interpolation ID 0 through 4; zero normalizes to linear.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the previous setting. Borrowers keep owners alive.
 */
asig_status asig_trig_env_set_interp(asig_trig_env *self, int mode);

/**
 * @brief Borrow the raw completion output, unaffected by envelope arithmetic.
 * @param self Initialized processor; hosts serialize processing and edits.
 * @return Stable nonscheduled descriptor valid until destruction. Multiple consumers may read it without consuming
 * events.
 */
const asig_stream *asig_trig_env_get_completion(asig_trig_env *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_TRIG_ENV_H
