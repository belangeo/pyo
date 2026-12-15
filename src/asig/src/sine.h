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
 * @file sine.h
 * @brief Sine-wave oscillator initialization, controls, and block processing.
 */

#ifndef ASIG_SINE_H
#define ASIG_SINE_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/* Forward declaration for asig_sine. */
typedef struct asig_sine asig_sine;

/**
 * @brief A simple sine wave oscillator.
 *
 * Use the initialization and control functions rather than modifying dispatch fields directly. Control
 * streams are borrowed. Keep initialized instances at stable addresses and destroy them before
 * reinitializing.
 *
 * Sine oscillator state and its owned output stream.
 */
struct asig_sine
{
    asig_object base; /**< Owned output, stream, configuration, and arithmetic state. */
    asig_sample pointer_pos; /**< Running oscillator position within the 512-sample lookup cycle. */
    double freq, phase; /**< Stored scalar frequency in Hz and phase offset in cycles. */
    /** @brief Borrowed frequency and phase controls; NULL selects the scalar value. */
    const asig_stream *freq_stream, *phase_stream;
    void (*kernel)(asig_sine *); /**< Cached oscillator kernel; configure through the parameter setters. */
};

/**
 * @brief Initialize an oscillator with an explicit sample rate and block size.
 *
 * Allocates one zeroed output buffer. Defaults are frequency 1000 Hz, phase offset 0 cycles, multiplier 1,
 * and offset 0. The owned stream starts inactive and unregistered. Call process directly or register and
 * start the stream for server-driven processing.
 *
 * The object and any connected sources must remain at stable addresses. Destroy the object before
 * reinitializing it. The allocator is copied and its context must outlive the object.
 *
 * @param[out] self Storage for the oscillator.
 * @param[in] sample_rate Finite, positive sampling rate in Hz.
 * @param[in] frames Positive number of samples processed per block.
 * @param[in] allocator Allocator callbacks, or NULL to use the standard allocator.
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
 * @see asig_sine_init_from_server, asig_sine_destroy
 */
asig_status asig_sine_init(asig_sine *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Initialize an oscillator using a server's effective configuration.
 *
 * Snapshots the sample rate and block size after applying the current resampling factor. Ending the
 * resampling block or later changing the server does not reconfigure this object. This function does not
 * register the stream. All initialization defaults, ownership rules, and failure cleanup match the explicit
 * initializer.
 *
 * @param[out] self Storage for the oscillator.
 * @param[in] server Initialized server with a valid effective sample rate and block size.
 * @param[in] allocator Allocator callbacks, or NULL to use the standard allocator.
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
 * @see asig_sine_init, asig_server_begin_resampling
 */
asig_status asig_sine_init_from_server(asig_sine *self, const asig_server *server, const asig_allocator *allocator);

/**
 * @brief Release the oscillator's owned memory and unregister its stream.
 *
 * Clears the complete state after freeing its output buffer. Connected source objects remain owned by the
 * caller.
 *
 * @param[in,out] self Initialized, zero-initialized, or failed-initialization state; NULL is allowed.
 *
 * @note Repeated calls are safe. Disconnect users of this object before destroying it.
 */
void asig_sine_destroy(asig_sine *self);

/**
 * @brief Reset the oscillator position.
 *
 * Sets the running oscillator position to zero without changing frequency, phase offset, arithmetic, stream
 * scheduling, or current output samples. The phase offset still applies on the next processing call.
 *
 * @param[in,out] self Initialized oscillator; NULL is allowed.
 */
void asig_sine_reset(asig_sine *self);

/**
 * @brief Set a scalar oscillator frequency.
 *
 * Disconnects the corresponding audio-rate source and stores the value in Hz. Negative values are supported.
 * Choose finite values whose table-position increments are representable.
 *
 * @param[in,out] self Initialized sine oscillator.
 * @param[in] value Frequency in Hz.
 */
void asig_sine_set_freq(asig_sine *self, double value);

/**
 * @brief Control oscillator frequency with an audio-rate source.
 *
 * Each source sample supplies the frequency in Hz. The source is borrowed. Passing NULL restores the last
 * scalar value.
 *
 * @param[in,out] self Initialized sine oscillator.
 * @param[in] source Control stream, or NULL to restore scalar mode.
 *
 * @pre A non-NULL source must remain alive and provide at least base.bufsize finite, representable control
 *     samples per processing call.
 *
 * @see asig_sine_set_freq
 */
void asig_sine_set_freq_stream(asig_sine *self, const asig_stream *source);

/**
 * @brief Set a scalar oscillator phase offset.
 *
 * Disconnects the corresponding audio-rate source and stores the value in cycles. Values outside [0, 1] are
 * wrapped during processing. Values must be finite and representable after conversion to table positions.
 *
 * @param[in,out] self Initialized sine oscillator.
 * @param[in] value Phase offset in cycles.
 */
void asig_sine_set_phase(asig_sine *self, double value);

/**
 * @brief Control oscillator phase offset with an audio-rate source.
 *
 * Each source sample supplies the phase offset in cycles. The source is borrowed. Passing NULL restores the
 * last scalar value.
 *
 * @param[in,out] self Initialized sine oscillator.
 * @param[in] source Control stream, or NULL to restore scalar mode.
 *
 * @pre A non-NULL source must remain alive and provide at least base.bufsize finite, representable control
 *     samples per processing call.
 *
 * @see asig_sine_set_phase
 */
void asig_sine_set_phase_stream(asig_sine *self, const asig_stream *source);

/**
 * @brief Generate one complete block of sine samples.
 *
 * Generates interpolated sine samples and then applies configured output arithmetic. Writes exactly
 * base.bufsize samples into the owned output buffer. Processing allocates no memory and runs regardless of
 * the stream's active flag.
 *
 * @param[in,out] self Initialized oscillator with valid input and control connections.
 *
 * @pre All borrowed source buffers must contain at least base.bufsize samples and remain valid throughout
 *     the call. Serialize access to this object.
 *
 * @see asig_sine_get_data, asig_sine_get_stream
 */
void asig_sine_process(asig_sine *self);

/**
 * @brief Set a scalar output multiplier.
 *
 * Disconnects any multiplication or division source and replaces the stored multiplier.
 *
 * @param[in,out] self Initialized sine oscillator.
 * @param[in] value Multiplier applied to each generated sample.
 *
 * @pre value must be finite and representable by the processing arithmetic.
 */
void asig_sine_set_mul(asig_sine *self, double value);

/**
 * @brief Multiply the output by an audio-rate source.
 *
 * Each generated sample is multiplied by the corresponding source sample. Passing NULL disconnects the
 * source and restores the stored scalar multiplier. The stream and its sample buffer are borrowed, not
 * copied or retained.
 *
 * @param[in,out] self Initialized sine oscillator.
 * @param[in] source Audio source, or NULL to restore scalar mode.
 *
 * @pre A non-NULL source must remain alive and expose at least the destination block size in valid, finite
 *     samples for each processing call.
 */
void asig_sine_set_mul_stream(asig_sine *self, const asig_stream *source);

/**
 * @brief Set a scalar output offset.
 *
 * Disconnects any addition or subtraction source and replaces the stored offset.
 *
 * @param[in,out] self Initialized sine oscillator.
 * @param[in] value Offset added after multiplication or division.
 *
 * @pre value must be finite and representable by the processing arithmetic.
 */
void asig_sine_set_add(asig_sine *self, double value);

/**
 * @brief Add an audio-rate source to the output.
 *
 * Each source sample is added after multiplication or division. Passing NULL disconnects the source and
 * restores the stored scalar offset. The stream and its sample buffer are borrowed, not copied or retained.
 *
 * @param[in,out] self Initialized sine oscillator.
 * @param[in] source Audio source, or NULL to restore scalar mode.
 *
 * @pre A non-NULL source must remain alive and expose at least the destination block size in valid, finite
 *     samples for each processing call.
 */
void asig_sine_set_add_stream(asig_sine *self, const asig_stream *source);

/**
 * @brief Set a scalar value to subtract from the output.
 *
 * Stores the negative of value as the additive offset and disconnects any addition or subtraction source.
 *
 * @param[in,out] self Initialized sine oscillator.
 * @param[in] value Value subtracted after multiplication or division.
 *
 * @pre value must be finite and representable by the processing arithmetic.
 */
void asig_sine_set_sub(asig_sine *self, double value);

/**
 * @brief Subtract an audio-rate source from the output.
 *
 * Each source sample is subtracted after multiplication or division. Passing NULL disconnects the source and
 * restores the stored scalar offset. The stream and its sample buffer are borrowed, not copied or retained.
 *
 * @param[in,out] self Initialized sine oscillator.
 * @param[in] source Audio source, or NULL to restore scalar mode.
 *
 * @pre A non-NULL source must remain alive and expose at least the destination block size in valid, finite
 *     samples for each processing call.
 */
void asig_sine_set_sub_stream(asig_sine *self, const asig_stream *source);

/**
 * @brief Set a scalar output divisor.
 *
 * Stores 1 / value as the multiplier and disconnects any multiplication or division source. A zero divisor
 * leaves the existing value, mode, and source unchanged.
 *
 * @param[in,out] self Initialized sine oscillator.
 * @param[in] value Nonzero divisor; zero requests no change.
 *
 * @pre value must be finite and representable by the processing arithmetic.
 */
void asig_sine_set_div(asig_sine *self, double value);

/**
 * @brief Divide the output by an audio-rate source.
 *
 * Each generated sample is divided by the corresponding source sample. Divisors strictly between -0.00001
 * and 0.00001 are replaced with positive 0.00001. Passing NULL disconnects the source and restores the
 * stored scalar multiplier. The stream and its sample buffer are borrowed, not copied or retained.
 *
 * @param[in,out] self Initialized sine oscillator.
 * @param[in] source Audio source, or NULL to restore scalar mode.
 *
 * @pre A non-NULL source must remain alive and expose at least the destination block size in valid, finite
 *     samples for each processing call.
 */
void asig_sine_set_div_stream(asig_sine *self, const asig_stream *source);

/**
 * @brief Enable processing without routing this object to an output channel.
 *
 * Starts immediately with no duration limit and disables output routing. The existing channel selection and
 * shared scheduling counter are preserved.
 *
 * @param[in,out] self Initialized sine oscillator.
 *
 * @note The stream must be registered with a server for automatic processing. Direct process calls do not
 *     require registration.
 *
 * @see asig_stream_start
 */
void asig_sine_play(asig_sine *self);

/**
 * @brief Enable processing and route the output to a server channel.
 *
 * Starts immediately with no duration limit. The channel is stored without wrapping; the server ignores
 * routes outside its configured channel range.
 *
 * @param[in,out] self Initialized sine oscillator.
 * @param[in] channel Zero-based destination channel.
 *
 * @see asig_stream_start, asig_server_add
 */
void asig_sine_out(asig_sine *self, int channel);

/**
 * @brief Disable processing and output routing, and clear the output buffer.
 *
 * Resets the channel to zero. A pending delayed start, duration, and shared scheduling counter are
 * preserved. To cancel a delayed activation, also clear the stream's buffer_count_wait field.
 *
 * @param[in,out] self Initialized sine oscillator.
 *
 * @see asig_stream_stop
 */
void asig_sine_stop(asig_sine *self);

/**
 * @brief Get the stream owned by this processor.
 *
 * @param[in,out] self Initialized oscillator.
 *
 * @return A borrowed, mutable stream pointer for registration, scheduling, and routing. Do not free it. It
 *     remains valid while the object exists.
 *
 * @see asig_server_add, asig_stream_start
 */
asig_stream *asig_sine_get_stream(asig_sine *self);

/**
 * @brief Get the processor's output sample buffer.
 *
 * @param[in,out] self Initialized oscillator.
 *
 * @return A borrowed array of base.bufsize samples, initially zeroed and overwritten by processing. Do not
 *     free it. The pointer is valid until the object is destroyed.
 */
asig_sample *asig_sine_get_data(asig_sine *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_SINE_H
