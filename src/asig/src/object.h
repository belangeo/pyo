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
 * @file object.h
 * @brief Common storage, arithmetic, and scheduling for audio processors.
 */

#ifndef ASIG_OBJECT_H
#define ASIG_OBJECT_H

#include "allocator.h"
#include "arithmetic.h"
#include "stream.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/* Forward declaration for asig_object. */
typedef struct asig_object asig_object;

/**
 * @brief Provides output arithmetic, scheduling and routing for an audio processor.
 *
 * Owns the output allocation and stream. Parameter streams and the callback owner are borrowed. Use the
 * arithmetic setters to keep dispatch consistent. Do not copy or move initialized state; stream connections
 * and callback owners require stable addresses.
 *
 * Common owned state for an audio processor.
 */
struct asig_object
{
    asig_allocator allocator; /**< Copied allocator used for owned storage; its context remains host-owned. */
    asig_stream stream; /**< Owned stream used for registration, scheduling, and output routing. */
    double sr; /**< Object sampling rate in Hz, fixed by initialization. */
    int bufsize; /**< Object block length in samples, fixed by initialization. */
    asig_sample *data; /**< Owned output array containing bufsize samples. */
    double mul; /**< Stored scalar multiplier, also retained while an audio source is selected. */
    double add; /**< Stored scalar additive offset, also retained while an audio source is selected. */
    const asig_stream *mul_stream; /**< Borrowed multiplication or division source, or NULL in scalar mode. */
    const asig_stream *add_stream; /**< Borrowed addition or subtraction source, or NULL in scalar mode. */
    int mul_mode; /**< Multiplication mode; changed by the arithmetic setters. */
    int add_mode; /**< Addition mode; changed by the arithmetic setters. */
    asig_postprocess_fn postprocess_kernel; /**< Cached arithmetic kernel selected by the setters. */
    void (*postprocess)(asig_object *); /**< Cached dispatcher that applies arithmetic to this object's output. */
};

/**
 * @brief Initialize the common state used by an audio processor.
 *
 * Allocates and zeroes an output buffer of frames samples, creates an inactive stream, and sets
 * multiplication to 1 and addition to 0. The processor is responsible for generating a complete block and
 * applying its configured arithmetic in the process callback. The stream passes object unchanged to that
 * callback.
 *
 * The allocator is copied; its context must remain valid until destruction. No ownership is taken of object.
 * Destroy an initialized base before initializing it again.
 *
 * @param[out] self Storage for the common object state.
 * @param[in] sample_rate Finite, positive sampling rate in Hz.
 * @param[in] frames Positive number of samples processed per block.
 * @param[in] allocator Allocator callbacks, or NULL to use the standard allocator.
 * @param[in] process Complete processor callback, or NULL when no stream callback is needed.
 * @param[in] object Borrowed owner pointer supplied to process and any stream lifetime callbacks.
 *
 * @retval ASIG_OK Initialization succeeded.
 *
 * @retval ASIG_INVALID_ARGUMENT Storage, configuration, or allocator callbacks are invalid.
 *
 * @retval ASIG_OUT_OF_MEMORY An allocation failed; initialized storage remains safe to destroy or initialize
 *     again.
 *
 * @pre self must not own resources from an earlier initialization.
 *
 * @see asig_object_destroy, asig_stream_init
 */
asig_status asig_object_init(
    asig_object *self,
    double sample_rate,
    int frames,
    const asig_allocator *allocator,
    void (*process)(void *object),
    void *object
);

/**
 * @brief Release an audio object's output buffer and unregister its stream.
 *
 * Disconnects the stream from its server, frees owned output storage, and clears the common state. Borrowed
 * source streams and the callback owner are not destroyed.
 *
 * @param[in,out] object Initialized, zero-initialized, or failed-initialization state; NULL is allowed.
 *
 * @note Repeated calls are safe. Do not use this object as a source after destruction.
 */
void asig_object_destroy(asig_object *object);

/**
 * @brief Set a scalar output multiplier.
 *
 * Disconnects any multiplication or division source and replaces the stored multiplier.
 *
 * @param[in,out] object Initialized common audio object.
 * @param[in] value Multiplier applied to each generated sample.
 *
 * @pre value must be finite and representable by the processing arithmetic.
 */
void asig_object_set_mul(asig_object *object, double value);

/**
 * @brief Set a scalar output offset.
 *
 * Disconnects any addition or subtraction source and replaces the stored offset.
 *
 * @param[in,out] object Initialized common audio object.
 * @param[in] value Offset added after multiplication or division.
 *
 * @pre value must be finite and representable by the processing arithmetic.
 */
void asig_object_set_add(asig_object *object, double value);

/**
 * @brief Set a scalar value to subtract from the output.
 *
 * Stores the negative of value as the additive offset and disconnects any addition or subtraction source.
 *
 * @param[in,out] object Initialized common audio object.
 * @param[in] value Value subtracted after multiplication or division.
 *
 * @pre value must be finite and representable by the processing arithmetic.
 */
void asig_object_set_sub(asig_object *object, double value);

/**
 * @brief Set a scalar output divisor.
 *
 * Stores 1 / value as the multiplier and disconnects any multiplication or division source. A zero divisor
 * leaves the existing value, mode, and source unchanged.
 *
 * @param[in,out] object Initialized common audio object.
 * @param[in] value Nonzero divisor; zero requests no change.
 *
 * @pre value must be finite and representable by the processing arithmetic.
 */
void asig_object_set_div(asig_object *object, double value);

/**
 * @brief Multiply the output by an audio-rate source.
 *
 * Each generated sample is multiplied by the corresponding source sample. Passing NULL disconnects the
 * source and restores the stored scalar multiplier. The stream and its sample buffer are borrowed, not
 * copied or retained.
 *
 * @param[in,out] object Initialized common audio object.
 * @param[in] source Audio source, or NULL to restore scalar mode.
 *
 * @pre A non-NULL source must remain alive and expose at least the destination block size in valid, finite
 *     samples for each processing call.
 */
void asig_object_set_mul_stream(asig_object *object, const asig_stream *source);

/**
 * @brief Add an audio-rate source to the output.
 *
 * Each source sample is added after multiplication or division. Passing NULL disconnects the source and
 * restores the stored scalar offset. The stream and its sample buffer are borrowed, not copied or retained.
 *
 * @param[in,out] object Initialized common audio object.
 * @param[in] source Audio source, or NULL to restore scalar mode.
 *
 * @pre A non-NULL source must remain alive and expose at least the destination block size in valid, finite
 *     samples for each processing call.
 */
void asig_object_set_add_stream(asig_object *object, const asig_stream *source);

/**
 * @brief Subtract an audio-rate source from the output.
 *
 * Each source sample is subtracted after multiplication or division. Passing NULL disconnects the source and
 * restores the stored scalar offset. The stream and its sample buffer are borrowed, not copied or retained.
 *
 * @param[in,out] object Initialized common audio object.
 * @param[in] source Audio source, or NULL to restore scalar mode.
 *
 * @pre A non-NULL source must remain alive and expose at least the destination block size in valid, finite
 *     samples for each processing call.
 */
void asig_object_set_sub_stream(asig_object *object, const asig_stream *source);

/**
 * @brief Divide the output by an audio-rate source.
 *
 * Each generated sample is divided by the corresponding source sample. Divisors strictly between -0.00001
 * and 0.00001 are replaced with positive 0.00001. Passing NULL disconnects the source and restores the
 * stored scalar multiplier. The stream and its sample buffer are borrowed, not copied or retained.
 *
 * @param[in,out] object Initialized common audio object.
 * @param[in] source Audio source, or NULL to restore scalar mode.
 *
 * @pre A non-NULL source must remain alive and expose at least the destination block size in valid, finite
 *     samples for each processing call.
 */
void asig_object_set_div_stream(asig_object *object, const asig_stream *source);

/**
 * @brief Enable processing without routing this object to an output channel.
 *
 * Starts immediately with no duration limit and disables output routing. The existing channel selection and
 * shared scheduling counter are preserved.
 *
 * @param[in,out] object Initialized common audio object.
 *
 * @note The stream must be registered with a server for automatic processing. Direct process calls do not
 *     require registration.
 *
 * @see asig_stream_start
 */
void asig_object_play(asig_object *object);

/**
 * @brief Enable processing and route the output to a server channel.
 *
 * Starts immediately with no duration limit. The channel is stored without wrapping; the server ignores
 * routes outside its configured channel range.
 *
 * @param[in,out] object Initialized common audio object.
 * @param[in] channel Zero-based destination channel.
 *
 * @see asig_stream_start, asig_server_add
 */
void asig_object_out(asig_object *object, int channel);

/**
 * @brief Disable processing and output routing, and clear the output buffer.
 *
 * Resets the channel to zero. A pending delayed start, duration, and shared scheduling counter are
 * preserved. To cancel a delayed activation, also clear the stream's buffer_count_wait field.
 *
 * @param[in,out] object Initialized common audio object.
 *
 * @see asig_stream_stop
 */
void asig_object_stop(asig_object *object);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_OBJECT_H
