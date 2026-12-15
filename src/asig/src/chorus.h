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
 * @file chorus.h
 * @brief Eight-voice chorus initialization, controls, and block processing.
 */

#ifndef ASIG_CHORUS_H
#define ASIG_CHORUS_H

#include "object.h"
#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/* Forward declaration for asig_chorus. */
typedef struct asig_chorus asig_chorus;

/**
 * @brief 8 modulated delay lines chorus processor.
 *
 * A chorus effect occurs when individual sounds with roughly the same timbre and nearly (but never
 * exactly) the same pitch converge and are perceived as one.
 *
 * Owns its output, stream, and delay buffers. Input and control streams are borrowed. Keep initialized
 * instances at stable addresses and use setters to keep processing configuration consistent.
 *
 * Eight-voice chorus state and its owned delay storage.
 */
struct asig_chorus
{
    asig_object base; /**< Owned output, stream, configuration, and arithmetic state. */
    const asig_stream *input; /**< Borrowed input stream with at least base.bufsize valid samples. */
    double depth, feedback, mix; /**< Stored scalar modulation depth, feedback, and dry/wet balance. */
    /** @brief Borrowed control streams; NULL selects each corresponding scalar. */
    const asig_stream *depth_stream, *feedback_stream, *mix_stream;
    asig_sample total_signal; /**< Working accumulator for the current wet output sample. */
    asig_sample delays[8], delay_devs[8]; /**< Per-voice delay centers and modulation amplitudes, in samples. */
    long size[8], in_count[8]; /**< Per-voice delay lengths and current write positions. */
    asig_sample *buffer[8]; /**< Owned delay arrays, each containing size + 2 samples. */
    asig_sample pointer_pos[8], inc[8]; /**< Per-voice modulation phases and increments in table-sample units. */
    void (*kernel)(asig_chorus *); /**< Cached wet-signal kernel; configure through the parameter setters. */
    void (*mix_func)(asig_chorus *); /**< Cached dry/wet mixing kernel; configure through the mix setters. */
};

/**
 * @brief Initialize a chorus processor with an explicit sample rate and block size.
 *
 * Allocates a zeroed output buffer and eight zeroed delay buffers. The sample rate must yield nonempty delay
 * buffers with representable indices. Defaults are depth 1, feedback 0.5, dry/wet balance 0.5, multiplier 1,
 * and offset 0. The owned stream starts inactive and unregistered. Call process directly or register and
 * start the stream for server-driven processing.
 *
 * The object and any connected sources must remain at stable addresses. Destroy the object before
 * reinitializing it. The allocator is copied and its context must outlive the object.
 *
 * @param[out] self Storage for the chorus processor.
 * @param[in] sample_rate Finite, positive sampling rate in Hz.
 * @param[in] frames Positive number of samples processed per block.
 * @param[in] input Borrowed input stream with at least frames valid samples; its data must not alias this
 *     processor's output.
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
 * @see asig_chorus_init_from_server, asig_chorus_destroy
 */
asig_status asig_chorus_init(
    asig_chorus *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Initialize a chorus processor using a server's effective configuration.
 *
 * Snapshots the sample rate and block size after applying the current resampling factor. Ending the
 * resampling block or later changing the server does not reconfigure this object. This function does not
 * register the stream. All initialization defaults, ownership rules, and failure cleanup match the explicit
 * initializer.
 *
 * @param[out] self Storage for the chorus processor.
 * @param[in] server Initialized server with a valid effective sample rate and block size.
 * @param[in] input Borrowed input stream with at least the effective block size in valid samples.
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
 * @see asig_chorus_init, asig_server_begin_resampling
 */
asig_status asig_chorus_init_from_server(
    asig_chorus *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
);

/**
 * @brief Release the chorus processor's owned memory and unregister its stream.
 *
 * Clears the complete state after freeing its output and delay buffers. Connected source objects remain
 * owned by the caller.
 *
 * @param[in,out] self Initialized, zero-initialized, or failed-initialization state; NULL is allowed.
 *
 * @note Repeated calls are safe. Disconnect users of this object before destroying it.
 */
void asig_chorus_destroy(asig_chorus *self);

/**
 * @brief Clear the chorus delay history.
 *
 * Zeroes the delay buffers without changing their read/write positions, modulation phases, parameters,
 * stream scheduling, or current output samples.
 *
 * @param[in,out] self Initialized chorus processor; NULL is allowed.
 */
void asig_chorus_reset(asig_chorus *self);

/**
 * @brief Replace the chorus input stream.
 *
 * Borrows the new stream without clearing delay history or resetting modulation phases. Validation failure
 * leaves the previous input unchanged.
 *
 * @param[in,out] self Initialized chorus processor.
 * @param[in] input Input stream with valid data containing at least base.bufsize samples.
 *
 * @retval ASIG_OK The input was connected.
 *
 * @retval ASIG_INVALID_ARGUMENT The input is NULL, has no data, is too short, or has the same data pointer
 *     as the output.
 *
 * @pre Keep the input stream and its data alive for every processing call that uses them. Input and output
 *     sample storage must not overlap.
 */
asig_status asig_chorus_set_input(asig_chorus *self, const asig_stream *input);

/**
 * @brief Set a scalar chorus modulation depth.
 *
 * Disconnects the corresponding audio-rate source. Depth is clamped to [0, 5] except when scalar depth is
 * combined with audio-rate feedback. In that mode the caller must supply a value in [0, 5] to keep delay
 * reads within their buffers.
 *
 * @param[in,out] self Initialized chorus processor.
 * @param[in] value Depth, normally in [0, 5].
 *
 * @pre value must be finite.
 */
void asig_chorus_set_depth(asig_chorus *self, double value);

/**
 * @brief Control chorus modulation depth with an audio-rate source.
 *
 * Processing clamps each depth sample to [0, 5]. With a scalar feedback parameter, feedback is used without
 * clamping. The source is borrowed. Passing NULL restores the last scalar value.
 *
 * @param[in,out] self Initialized chorus processor.
 * @param[in] source Control stream, or NULL to restore scalar mode.
 *
 * @pre A non-NULL source must remain alive and provide at least base.bufsize finite control samples per
 *     processing call.
 *
 * @see asig_chorus_set_depth
 */
void asig_chorus_set_depth_stream(asig_chorus *self, const asig_stream *source);

/**
 * @brief Set a scalar chorus feedback amount.
 *
 * Disconnects the corresponding audio-rate source. Feedback is clamped to [0, 1] except when scalar feedback
 * is combined with audio-rate depth. That combination uses the scalar feedback without clamping.
 *
 * @param[in,out] self Initialized chorus processor.
 * @param[in] value Feedback, normally in [0, 1].
 *
 * @pre value must be finite.
 */
void asig_chorus_set_feedback(asig_chorus *self, double value);

/**
 * @brief Control chorus feedback amount with an audio-rate source.
 *
 * Processing clamps each feedback sample to [0, 1]. Scalar depth must be in [0, 5] when it is combined with
 * this audio-rate feedback. The source is borrowed. Passing NULL restores the last scalar value.
 *
 * @param[in,out] self Initialized chorus processor.
 * @param[in] source Control stream, or NULL to restore scalar mode.
 *
 * @pre A non-NULL source must remain alive and provide at least base.bufsize finite control samples per
 *     processing call.
 *
 * @see asig_chorus_set_feedback
 */
void asig_chorus_set_feedback_stream(asig_chorus *self, const asig_stream *source);

/**
 * @brief Set a scalar chorus dry/wet balance.
 *
 * Disconnects the corresponding audio-rate source. Processing clamps balance to [0, 1].
 *
 * @param[in,out] self Initialized chorus processor.
 * @param[in] value Balance: 0 is fully dry and 1 is fully wet.
 *
 * @pre value must be finite.
 */
void asig_chorus_set_mix(asig_chorus *self, double value);

/**
 * @brief Control chorus dry/wet balance with an audio-rate source.
 *
 * Processing clamps each balance sample to [0, 1]; 0 is dry and 1 is wet. The source is borrowed. Passing
 * NULL restores the last scalar value.
 *
 * @param[in,out] self Initialized chorus processor.
 * @param[in] source Control stream, or NULL to restore scalar mode.
 *
 * @pre A non-NULL source must remain alive and provide at least base.bufsize finite control samples per
 *     processing call.
 *
 * @see asig_chorus_set_mix
 */
void asig_chorus_set_mix_stream(asig_chorus *self, const asig_stream *source);

/**
 * @brief Generate one complete block of chorus output.
 *
 * Processes the input through the delay voices, combines dry and wet signals, and applies configured output
 * arithmetic. Writes exactly base.bufsize samples into the owned output buffer. Processing allocates no
 * memory and runs regardless of the stream's active flag.
 *
 * @param[in,out] self Initialized chorus processor with valid input and control connections.
 *
 * @pre All borrowed source buffers must contain at least base.bufsize samples and remain valid throughout
 *     the call. Serialize access to this object.
 *
 * @note Scalar depth must be in [0, 5] when audio-rate feedback is connected.
 *     Depth, feedback, and balance controls must be finite.
 *
 * @see asig_chorus_get_data, asig_chorus_get_stream
 */
void asig_chorus_process(asig_chorus *self);

/**
 * @brief Set a scalar output multiplier.
 *
 * Disconnects any multiplication or division source and replaces the stored multiplier.
 *
 * @param[in,out] self Initialized chorus processor.
 * @param[in] value Multiplier applied to each generated sample.
 *
 * @pre value must be finite and representable by the processing arithmetic.
 */
void asig_chorus_set_mul(asig_chorus *self, double value);

/**
 * @brief Multiply the output by an audio-rate source.
 *
 * Each generated sample is multiplied by the corresponding source sample. Passing NULL disconnects the
 * source and restores the stored scalar multiplier. The stream and its sample buffer are borrowed, not
 * copied or retained.
 *
 * @param[in,out] self Initialized chorus processor.
 * @param[in] source Audio source, or NULL to restore scalar mode.
 *
 * @pre A non-NULL source must remain alive and expose at least the destination block size in valid, finite
 *     samples for each processing call.
 */
void asig_chorus_set_mul_stream(asig_chorus *self, const asig_stream *source);

/**
 * @brief Set a scalar output offset.
 *
 * Disconnects any addition or subtraction source and replaces the stored offset.
 *
 * @param[in,out] self Initialized chorus processor.
 * @param[in] value Offset added after multiplication or division.
 *
 * @pre value must be finite and representable by the processing arithmetic.
 */
void asig_chorus_set_add(asig_chorus *self, double value);

/**
 * @brief Add an audio-rate source to the output.
 *
 * Each source sample is added after multiplication or division. Passing NULL disconnects the source and
 * restores the stored scalar offset. The stream and its sample buffer are borrowed, not copied or retained.
 *
 * @param[in,out] self Initialized chorus processor.
 * @param[in] source Audio source, or NULL to restore scalar mode.
 *
 * @pre A non-NULL source must remain alive and expose at least the destination block size in valid, finite
 *     samples for each processing call.
 */
void asig_chorus_set_add_stream(asig_chorus *self, const asig_stream *source);

/**
 * @brief Set a scalar value to subtract from the output.
 *
 * Stores the negative of value as the additive offset and disconnects any addition or subtraction source.
 *
 * @param[in,out] self Initialized chorus processor.
 * @param[in] value Value subtracted after multiplication or division.
 *
 * @pre value must be finite and representable by the processing arithmetic.
 */
void asig_chorus_set_sub(asig_chorus *self, double value);

/**
 * @brief Subtract an audio-rate source from the output.
 *
 * Each source sample is subtracted after multiplication or division. Passing NULL disconnects the source and
 * restores the stored scalar offset. The stream and its sample buffer are borrowed, not copied or retained.
 *
 * @param[in,out] self Initialized chorus processor.
 * @param[in] source Audio source, or NULL to restore scalar mode.
 *
 * @pre A non-NULL source must remain alive and expose at least the destination block size in valid, finite
 *     samples for each processing call.
 */
void asig_chorus_set_sub_stream(asig_chorus *self, const asig_stream *source);

/**
 * @brief Set a scalar output divisor.
 *
 * Stores 1 / value as the multiplier and disconnects any multiplication or division source. A zero divisor
 * leaves the existing value, mode, and source unchanged.
 *
 * @param[in,out] self Initialized chorus processor.
 * @param[in] value Nonzero divisor; zero requests no change.
 *
 * @pre value must be finite and representable by the processing arithmetic.
 */
void asig_chorus_set_div(asig_chorus *self, double value);

/**
 * @brief Divide the output by an audio-rate source.
 *
 * Each generated sample is divided by the corresponding source sample. Divisors strictly between -0.00001
 * and 0.00001 are replaced with positive 0.00001. Passing NULL disconnects the source and restores the
 * stored scalar multiplier. The stream and its sample buffer are borrowed, not copied or retained.
 *
 * @param[in,out] self Initialized chorus processor.
 * @param[in] source Audio source, or NULL to restore scalar mode.
 *
 * @pre A non-NULL source must remain alive and expose at least the destination block size in valid, finite
 *     samples for each processing call.
 */
void asig_chorus_set_div_stream(asig_chorus *self, const asig_stream *source);

/**
 * @brief Enable processing without routing this object to an output channel.
 *
 * Starts immediately with no duration limit and disables output routing. The existing channel selection and
 * shared scheduling counter are preserved.
 *
 * @param[in,out] self Initialized chorus processor.
 *
 * @note The stream must be registered with a server for automatic processing. Direct process calls do not
 *     require registration.
 *
 * @see asig_stream_start
 */
void asig_chorus_play(asig_chorus *self);

/**
 * @brief Enable processing and route the output to a server channel.
 *
 * Starts immediately with no duration limit. The channel is stored without wrapping; the server ignores
 * routes outside its configured channel range.
 *
 * @param[in,out] self Initialized chorus processor.
 * @param[in] channel Zero-based destination channel.
 *
 * @see asig_stream_start, asig_server_add
 */
void asig_chorus_out(asig_chorus *self, int channel);

/**
 * @brief Disable processing and output routing, and clear the output buffer.
 *
 * Resets the channel to zero. A pending delayed start, duration, and shared scheduling counter are
 * preserved. To cancel a delayed activation, also clear the stream's buffer_count_wait field.
 *
 * @param[in,out] self Initialized chorus processor.
 *
 * @see asig_stream_stop
 */
void asig_chorus_stop(asig_chorus *self);

/**
 * @brief Get the stream owned by this processor.
 *
 * @param[in,out] self Initialized chorus processor.
 *
 * @return A borrowed, mutable stream pointer for registration, scheduling, and routing. Do not free it. It
 *     remains valid while the object exists.
 *
 * @see asig_server_add, asig_stream_start
 */
asig_stream *asig_chorus_get_stream(asig_chorus *self);

/**
 * @brief Get the processor's output sample buffer.
 *
 * @param[in,out] self Initialized chorus processor.
 *
 * @return A borrowed array of base.bufsize samples, initially zeroed and overwritten by processing. Do not
 *     free it. The pointer is valid until the object is destroyed.
 */
asig_sample *asig_chorus_get_data(asig_chorus *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_CHORUS_H
