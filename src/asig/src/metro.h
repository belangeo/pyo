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

/** @file metro.h
 * @brief Periodic unit pulses carried by an ordinary audio stream.
 */
#ifndef ASIG_METRO_H
#define ASIG_METRO_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Generates isochronous trigger signals.
 *
 * A trigger is an audio signal with a value of 1 surrounded by 0s.
 *
 * The host starts the metro; initialization does not start it.
 *
 * Periodic unit pulses carried by an ordinary audio stream. Initialized objects own their buffers; do
 * not copy or move them.
 */
typedef struct
{
    asig_object base; /**< Owned audio output, scheduling and arithmetic. */
    double time; /**< Scalar period in seconds. */
    const asig_stream *time_stream; /**< Borrowed optional audio period control. */
    double sample_to_sec; /**< Seconds advanced per processed sample. */
    double current_time; /**< Double precision elapsed clock. */
    double offset; /**< Fixed normalized pulse offset in [0,1). */
    int flag; /**< Armed pulse flag. */
} asig_metro;

/**
 * @brief Initialize an inactive processor without registering it.
 * @param self Uninitialized or destroyed storage; failed initialization is safe to destroy.
 * @param sample_rate Finite positive rate in Hz.
 * @param frames Positive block length in samples.
 * @param offset Finite normalized offset in [0,1); the interval defaults to one second.
 * @param allocator Copied callbacks or NULL for default allocation; context must outlive the object. May point inside
 * self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves destroyable storage.
 */
asig_status asig_metro_init(
    asig_metro *self,
    double sample_rate,
    int frames,
    double offset,
    const asig_allocator *allocator
);

/**
 * @brief Initialize using the effective server configuration.
 * @param self Uninitialized or destroyed storage.
 * @param server Initialized server whose effective rate and block size are copied.
 * @param offset Finite normalized offset in [0,1); the interval defaults to one second.
 * @param allocator Copied callbacks or NULL for default allocation; context must outlive the object. May point inside
 * self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; no registration is performed.
 */
asig_status asig_metro_init_from_server(
    asig_metro *self,
    const asig_server *server,
    double offset,
    const asig_allocator *allocator
);

/**
 * @brief Unregister and free owned outputs; disconnect borrowers first.
 * @param self Initialized, zero-initialized, or destroyed storage; NULL is accepted.
 * Borrowed sources are unchanged. Repeated calls are safe.
 */
void asig_metro_destroy(asig_metro *self);

/**
 * @brief Generate one complete block without allocating.
 * @param self Initialized processor; hosts serialize processing and edits.
 * All borrowed descriptors and storage must remain alive. Applies base arithmetic. Invalid audio periods emit zero
 * and advance the clock without changing the armed flag. Clock overflow saturates at DBL_MAX.
 */
void asig_metro_process(asig_metro *self);

/**
 * @brief Start processing without routing audio; preserve playback state.
 * @param self Initialized processor; hosts serialize processing and edits.
 * Does not reset the clock or armed flag.
 */
void asig_metro_play(asig_metro *self);

/**
 * @brief Stop scheduling and clear outputs; preserve playback state.
 * @param self Initialized processor; hosts serialize processing and edits.
 * Does not reset the clock or armed flag.
 */
void asig_metro_stop(asig_metro *self);

/**
 * @brief Borrow the stable scheduling and audio descriptor.
 * @param self Initialized processor; hosts serialize processing and edits.
 * @return Borrowed descriptor valid until destruction; do not free it.
 */
asig_stream *asig_metro_get_stream(asig_metro *self);

/**
 * @brief Set a scalar period and disconnect the audio period source.
 * @param self Initialized processor; hosts serialize processing and edits.
 * @param value Finite positive period in seconds; sub-sample periods retain wrap-branch behavior.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves state.
 */
asig_status asig_metro_set_time(asig_metro *self, double value);

/**
 * @brief Connect a borrowed audio period source.
 * @param self Initialized processor; hosts serialize processing and edits.
 * @param source Initialized source with at least base.bufsize samples; kept alive while connected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves state.
 */
asig_status asig_metro_set_time_stream(asig_metro *self, const asig_stream *source);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_METRO_H
