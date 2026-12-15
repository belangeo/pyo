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

/**
 * @file stream.h
 * @brief Borrowed audio buffers, callbacks, and block-based stream scheduling.
 */

#ifndef ASIG_STREAM_H
#define ASIG_STREAM_H

#include "types.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/* Forward declaration of the stream registration owner. */
struct asig_server;

/**
 * @brief Schedules processor callbacks and routes audio to output channels.
 *
 * The stream borrows its data buffer and callback owner. The server borrows the stream itself. Set optional
 * on_duration and paired retain/release callbacks after initialization when the host needs custom expiry or
 * lifetime handling. All callbacks receive object unchanged. Retain/release surround an active stream's
 * processing, mixing, and duration callback. They are not registration ownership hooks.
 *
 * Scheduling, routing, callbacks, and borrowed storage for an audio stream.
 */
typedef struct
{
    struct asig_server *server; /**< Borrowed registration owner, or NULL when unregistered. */
    int sid, chnl, bufsize, active, todac; /**< Stream ID, zero-based channel, buffer length, activity flag, and routing flag. */
    int duration, buffer_count_wait, buffer_count; /**< Active duration, pending wait, and shared counter, all measured in blocks. */
    asig_sample *data; /**< Borrowed array of bufsize samples, or NULL when no audio buffer is available. */
    void *object; /**< Borrowed owner passed unchanged to all stream callbacks. */

    /**
     * @brief Process the owner's complete output block.
     *
     * May be NULL. The owner must remain valid until processing, mixing, and duration handling have finished.
     *
     * @param[in] object Borrowed stream owner.
     */
    void (*process)(void *object);

    /**
     * @brief Handle expiry of an active duration.
     *
     * May be NULL to use the default stop. A custom callback can keep the stream active for a release tail.
     *
     * @param[in] object Borrowed stream owner.
     */
    void (*on_duration)(void *object);


    /**
     * @brief Retain the owner before active-stream processing.
     *
     * Optional; install together with release when callbacks can drop the owner's last external reference.
     *
     * @param[in] object Borrowed stream owner.
     */
    void (*retain)(void *object);

    /**
     * @brief Release the owner after processing, mixing, and duration handling.
     *
     * Optional counterpart to retain. The renderer saves the callback and owner before invoking process.
     *
     * @param[in] object Borrowed stream owner.
     */
    void (*release)(void *object);
} asig_stream;

/**
 * @brief Check that a stream provides a sample buffer of sufficient length.
 *
 * Only the descriptor, data pointer, and buffer length are checked. Callbacks, routing, activity,
 * and server registration are optional. The owner remains responsible for the actual allocation
 * size and buffer lifetime. This function does not modify or retain the stream.
 *
 * @param self Stream descriptor to inspect, or NULL.
 * @param frames Required sample count; must be nonnegative. Zero requires a data pointer but
 *     allows a zero-length buffer.
 * @retval 1 The stream has a data pointer and at least frames samples.
 * @retval 0 The stream or its data pointer is NULL, frames is negative, or the buffer is too short.
 */
int asig_stream_is_valid(const asig_stream *self, int frames);

/**
 * @brief Initialize scheduling and callbacks for a borrowed sample buffer.
 *
 * Clears all stream fields, including registration, routing, duration, wait counts, and optional callbacks.
 * Stores data, process, and object without taking ownership. The stream starts inactive with stream ID zero.
 *
 * @param[out] stream Stream storage to initialize.
 * @param[in] frames Nonnegative buffer length in samples.
 * @param[in,out] data Borrowed sample buffer of at least frames samples, or NULL when no data is available.
 * @param[in] process Callback that processes the owner, or NULL to omit processing.
 * @param[in] object Borrowed owner pointer passed unchanged to process and optional stream callbacks.
 *
 * @pre The stream must not be registered with a server. Keep supplied buffers and callback owners alive
 *     while the stream uses them.
 */
void asig_stream_init(asig_stream *stream, int frames, asig_sample *data, void (*process)(void *object), void *object);

/**
 * @brief Start processing immediately or schedule activation after a block delay.
 *
 * Sets routing, duration, and the pending wait. A nonpositive wait activates immediately. A positive wait
 * clears the sample buffer and leaves the stream inactive; activation occurs after that many wait
 * traversals, with processing starting on the following traversal. The shared buffer_count is preserved
 * rather than restarted.
 *
 * @param[in,out] stream Initialized stream.
 * @param[in] wait_blocks Delay in block traversals; values less than or equal to zero start immediately.
 * @param[in] duration_blocks Number of active blocks before expiry; zero means no duration limit.
 * @param[in] channel Zero-based output channel; stored even when routing is disabled.
 * @param[in] to_output Nonzero to route audio, or zero to process without output routing.
 *
 * @pre duration_blocks must be nonnegative. The stream must be registered for server-driven scheduling.
 *
 * @note Set buffer_count to zero before starting if a fresh counter is required. Hosts convert time units to
 *     blocks.
 *
 * @see asig_stream_increment_wait, asig_stream_increment_duration
 */
void asig_stream_start(asig_stream *stream, int wait_blocks, int duration_blocks, int channel, int to_output);

/**
 * @brief Stop processing and output routing, and zero the sample buffer.
 *
 * Clears active, chnl, and todac. The pending wait, duration, and shared scheduling counter are unchanged,
 * so a previously delayed stream may still become active later.
 *
 * @param[in,out] stream Initialized stream.
 *
 * @note Set buffer_count_wait to zero as well to cancel a pending delayed start.
 */
void asig_stream_stop(asig_stream *stream);

/**
 * @brief Advance a delayed stream's shared block counter.
 *
 * When the counter reaches buffer_count_wait, activates the stream and clears the wait and counter. The server
 * normally performs this operation automatically.
 *
 * @param[in,out] stream Initialized stream with a pending delayed activation.
 *
 * @pre The stream is inactive and buffer_count_wait is positive.
 */
void asig_stream_increment_wait(asig_stream *stream);

/**
 * @brief Advance the active duration and handle expiry.
 *
 * On expiry, invokes on_duration(object) if installed; otherwise stops and clears the stream output. It then
 * clears duration and buffer_count. A duration callback may leave the stream active to produce a release
 * tail. The server normally performs this operation automatically.
 *
 * @param[in,out] stream Initialized stream whose active duration is being counted.
 *
 * @retval 0 The configured duration has not yet expired.
 *
 * @retval 1 The duration expired and its callback or default stop was performed.
 *
 * @pre duration is positive. The stream and its owner must remain valid until this call returns, including
 *     during a custom callback.
 */
int asig_stream_increment_duration(asig_stream *stream);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_STREAM_H
