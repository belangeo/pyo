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
 * @file server.h
 * @brief Ordered stream rendering, output mixing, and effective configuration.
 */

#ifndef ASIG_SERVER_H
#define ASIG_SERVER_H

#include "allocator.h"
#include "stream.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Check whether a sample rate is finite and positive.
 *
 * Performs no allocation and does not change server state. Individual objects may impose
 * additional upper limits on supported rates.
 *
 * @param sample_rate Sample rate in Hz to inspect.
 * @retval 1 The rate is finite and greater than zero.
 * @retval 0 The rate is zero, negative, infinite, or NaN.
 */
int asig_sample_rate_is_valid(double sample_rate);

/**
 * @brief Main processing audio loop renderer.
 *
 * The server keeps track of registered audio streams and renders them in order, combining routed outputs
 * into the configured output channels. Initialize the server before creating a signal processing chain
 * from its configuration. Audio and MIDI device communication is provided by separate backend objects.
 *
 * Owns registry and planar mixing allocations. Registered streams and callback owners remain host-owned. The
 * host may change amp between serialized rendering calls to select a new target output gain. Use
 * configuration and registry functions for other state changes. Do not copy or move initialized servers.
 *
 * Renderer state, base configuration, and an ordered borrowed stream registry.
 */
typedef struct asig_server
{
    asig_allocator allocator; /**< Copied allocator for registry and mixing allocations. */
    double sampling_rate; /**< Base rendering sample rate in Hz. */
    int buffer_size, nchnls; /**< Base frames per block and output channel count. */
    /** @brief Current effective-configuration factor and the previously active factor. */
    int current_resampling, last_resampling;
    asig_stream **streams; /**< Owned ordered array of borrowed stream pointers. */
    size_t capacity; /**< Allocated number of stream pointer slots. */
    int stream_count, next_stream_id; /**< Registered stream count and next automatically generated ID. */
    asig_sample *mix_buffer; /**< Owned planar scratch buffer with buffer_size * nchnls samples. */
    /** @brief Target gain and internal gain-ramp state; hosts may set amp between calls. */
    asig_sample amp, last_amp, current_amp, step_val;
    int time_step, time_count; /**< Gain-ramp length and progress, measured in samples. */
    unsigned long elapsed_samples; /**< Number of base-rate samples rendered since initialization or host reset. */
} asig_server;

/**
 * @brief Optional synchronous callbacks around each rendered block.
 *
 * Each callback receives the context passed to asig_server_process(). NULL callback fields are skipped.
 * These callbacks do not take ownership of context.
 */
typedef struct
{
    /**
     * @brief Run before stream traversal.
     *
     * Runs after target gain is captured and mixing storage is cleared. Changes to amp apply to the following
     * block.
     *
     * @param[in] context Borrowed host state passed to asig_server_process().
     */
    void (*before_block)(void *context);

    /**
     * @brief Run after stream traversal and before elapsed-time advancement.
     *
     * The output buffer still contains the preceding block, and elapsed_samples still refers to the start of this
     * block.
     *
     * @param[in] context Borrowed host state passed to asig_server_process().
     */
    void (*after_streams)(void *context);

    /**
     * @brief Run after elapsed-time advancement and before output conversion.
     *
     * The new interleaved output has not been written yet.
     *
     * @param[in] context Borrowed host state passed to asig_server_process().
     */
    void (*before_output)(void *context);
} asig_server_hooks;

/**
 * @brief Initialize a renderer and its stream registry.
 *
 * Creates an empty registry without allocating buffers. Sets target gain to 1 and current/previous
 * resampling factors to 1. Call configure before rendering or creating objects from the effective
 * configuration. The allocator is copied; its context must outlive all server allocations.
 *
 * @param[out] server Server storage to initialize.
 * @param[in] allocator Allocator callbacks, or NULL to use the standard allocator.
 *
 * @retval ASIG_OK The server was initialized.
 *
 * @retval ASIG_INVALID_ARGUMENT server is NULL or an allocator callback is missing.
 *
 * @pre server must not own resources from an earlier initialization.
 *
 * @see asig_server_configure, asig_server_destroy
 */
asig_status asig_server_init(asig_server *server, const asig_allocator *allocator);

/**
 * @brief Set the base rendering dimensions and allocate mixing storage.
 *
 * The registry must be empty. The selected resampling factor must produce a valid effective configuration
 * for the new dimensions. Failure leaves the existing configuration and mixing buffer intact.
 *
 * @param[in,out] server Initialized server.
 * @param[in] sample_rate Finite base sampling rate in Hz, greater than zero and no greater than INT_MAX.
 * @param[in] frames Positive base block length in samples per channel.
 * @param[in] channels Positive number of output channels.
 *
 * @retval ASIG_OK The configuration and mixing buffer were updated.
 *
 * @retval ASIG_INVALID_ARGUMENT The server is uninitialized, streams are registered, dimensions overflow, or
 *     base/effective dimensions are invalid.
 *
 * @retval ASIG_OUT_OF_MEMORY Mixing storage could not be allocated or resized.
 *
 * @pre Do not configure the server during rendering.
 *
 * @see asig_server_clear
 */
asig_status asig_server_configure(asig_server *server, double sample_rate, int frames, int channels);

/**
 * @brief Disconnect all streams and free server-owned allocations.
 *
 * Frees registry and mixing storage, then clears the server state. Borrowed streams, processors, sample
 * buffers, and callback owners are not destroyed. Connected processors can be destroyed afterward.
 *
 * @param[in,out] server Initialized, zero-initialized, or failed-initialization state; NULL is allowed.
 *
 * @note Repeated calls are safe. Do not destroy a server during rendering.
 */
void asig_server_destroy(asig_server *server);

/**
 * @brief Get the effective sampling rate for new objects.
 *
 * Applies the current resampling factor to the base sampling_rate. Rendering continues to use base
 * dimensions, and existing objects retain their initialization configuration.
 *
 * @param[in] server Initialized server.
 *
 * @return The effective sampling rate in Hz; zero before a base configuration has been supplied.
 *
 * @see asig_server_begin_resampling
 */
double asig_server_get_sample_rate(const asig_server *server);

/**
 * @brief Get the effective block size for new objects.
 *
 * Applies the current resampling factor to the base buffer_size. Rendering continues to use base dimensions,
 * and existing objects retain their initialization configuration. Downsampling uses integer division for the
 * block size.
 *
 * @param[in] server Initialized server.
 *
 * @return The effective block size in samples per channel; zero before a base configuration has been
 *     supplied.
 *
 * @see asig_server_begin_resampling
 */
int asig_server_get_buffer_size(const asig_server *server);

/**
 * @brief Select a resampling factor for effective object configuration.
 *
 * Positive powers of two multiply the base sample rate and block size. Negative powers of two divide them by
 * the factor's magnitude; block-size division truncates to an integer. Records the old factor as the
 * previous factor. Calls replace the current factor rather than form a stack. Neither existing objects nor
 * rendering dimensions are changed.
 *
 * @param[in,out] server Initialized server with valid base dimensions.
 * @param[in] factor Nonzero signed power of two; positive upsamples and negative downsamples.
 *
 * @retval ASIG_OK The previous and current factors were updated.
 *
 * @retval ASIG_INVALID_ARGUMENT The factor or base dimensions are invalid, or the effective rate/block size
 *     is unrepresentable or empty. No factor is changed.
 *
 * @see asig_server_end_resampling, asig_server_get_resampling
 */
asig_status asig_server_begin_resampling(asig_server *server, int factor);

/**
 * @brief Restore the effective configuration to the base dimensions.
 *
 * Records the current factor as the previous factor, then sets the current factor to 1. This does not
 * restore an earlier nested factor or reconfigure any objects.
 *
 * @param[in,out] server Initialized server.
 */
void asig_server_end_resampling(asig_server *server);

/**
 * @brief Get the factor used for effective object configuration.
 *
 * @param[in] server Initialized server.
 *
 * @return The current signed resampling factor; initially 1.
 */
int asig_server_get_resampling(const asig_server *server);

/**
 * @brief Get the factor recorded before the last resampling change.
 *
 * @param[in] server Initialized server.
 *
 * @return The factor active before the last successful begin/end call; initially 1.
 */
int asig_server_get_last_resampling(const asig_server *server);

/**
 * @brief Remove every stream registration without destroying streams.
 *
 * Clears each stream's server link and empties the registry. Retains registry capacity, stream IDs,
 * scheduling state, gain state, and elapsed sample count.
 *
 * @param[in,out] server Initialized server.
 */
void asig_server_clear(asig_server *server);

/**
 * @brief Reserve space for an ordered stream registry.
 *
 * Growing capacity may allocate or resize storage. Requests no larger than the existing capacity succeed
 * without allocation and do not shrink it. Registered streams and their order are preserved. Reserve before
 * rendering when callback-driven additions must avoid allocation.
 *
 * @param[in,out] server Initialized server.
 * @param[in] capacity Required number of stream slots; must fit in int and an allocation size.
 *
 * @retval ASIG_OK At least capacity slots are available.
 *
 * @retval ASIG_INVALID_ARGUMENT The server is uninitialized or the requested capacity is unrepresentable.
 *
 * @retval ASIG_OUT_OF_MEMORY Registry storage could not be grown; existing storage and registrations remain
 *     valid.
 */
asig_status asig_server_reserve(asig_server *server, size_t capacity);

/**
 * @brief Allocate the next server-generated stream ID.
 *
 * @param[in,out] server Initialized server.
 *
 * @return A positive ID, or -1 when the counter reaches INT_MAX. The counter is not reset by clear().
 */
int asig_server_new_stream_id(asig_server *server);

/**
 * @brief Append a borrowed stream to the processing registry.
 *
 * A stream can belong to only one server and cannot be added twice. If its ID is zero, assigns a new
 * server-generated ID; otherwise preserves its existing ID. No ownership or registration-time lifetime
 * reference is acquired. Registration may grow the registry allocation.
 *
 * @param[in,out] server Initialized server.
 * @param[in,out] stream Initialized stream that remains alive until removed, cleared, or automatically
 *     unregistered by its owner.
 *
 * @retval ASIG_OK The stream was appended and its server link was set.
 *
 * @retval ASIG_INVALID_ARGUMENT The arguments, registration ownership, or registry/ID limits prevent
 *     registration.
 *
 * @retval ASIG_OUT_OF_MEMORY The registry could not be grown.
 *
 * @see asig_server_remove, asig_server_reserve
 */
asig_status asig_server_add(asig_server *server, asig_stream *stream);

/**
 * @brief Remove one borrowed stream from the registry.
 *
 * Preserves the relative order of the remaining streams and clears the removed stream's server link. Does
 * not stop the stream, release its storage, or change its ID.
 *
 * @param[in,out] server Initialized server.
 * @param[in,out] stream Stream to find by pointer identity.
 *
 * @retval 1 The stream was found and removed.
 *
 * @retval 0 The stream was not registered with this server.
 */
int asig_server_remove(asig_server *server, asig_stream *stream);

/**
 * @brief Move a registered stream immediately before another one.
 *
 * Both streams must be registered with this server. Passing the same stream for both arguments moves that
 * entry to the end. The operation does not allocate or change stream IDs.
 *
 * @param[in,out] server Initialized server.
 * @param[in,out] stream Registered stream to move.
 * @param[in] reference Registered stream that should follow stream.
 *
 * @retval ASIG_OK The registry order was updated.
 *
 * @retval ASIG_INVALID_ARGUMENT At least one stream is not registered with this server.
 */
asig_status asig_server_move_before(asig_server *server, asig_stream *stream, asig_stream *reference);

/**
 * @brief Render one block into an interleaved floating-point output buffer.
 *
 * Processes active streams in registry order, advances delayed starts and durations, mixes valid output
 * routes, and applies a linear gain ramp to the target amp. Streams with invalid channels, missing data, or
 * buffers shorter than the base block size do not contribute to output. Non-routed streams may process
 * different block sizes. Output samples are float in either library precision.
 *
 * The target gain is captured before before_block. after_streams observes the previous output buffer and the
 * old elapsed sample count. The elapsed count is then advanced, before_output is called, and the new output
 * is written. Gain changes made by callbacks affect the next block.
 *
 * Callbacks may synchronously add, remove, or reorder streams. Traversal uses the live registry: removing
 * the current or an earlier entry may skip a successor, and moving an entry before the current one may
 * repeat processing. Stream lifetime hooks protect owners through processing, mixing, and duration handling
 * when supplied.
 *
 * The renderer itself does not allocate. Callback code and registry growth may allocate unless sufficient
 * capacity has been reserved.
 *
 * @param[in,out] server Configured server and live registry.
 * @param[out] output Writable array of buffer_size * nchnls float samples.
 * @param[in] hooks Optional callback set, or NULL.
 * @param[in] context Borrowed state passed unchanged to server hooks; may be NULL.
 *
 * @pre Serialize access to server, streams, and sample buffers. Do not render recursively or
 *     configure/destroy the server during rendering. Keep registered streams, their buffers, and callback
 *     owners alive while used.
 *
 * @see asig_server_hooks, asig_stream
 */
void asig_server_process(asig_server *server, float *output, const asig_server_hooks *hooks, void *context);

/**
 * @brief Measure the squared peak amplitude of each interleaved channel.
 *
 * Writes max(sample * sample) for each channel, starting from zero. NaN samples are ignored. This is a
 * squared peak measurement, not RMS.
 *
 * @param[in] output Interleaved input containing frames * channels float samples.
 * @param[in] frames Nonnegative frame count.
 * @param[in] channels Positive channel count.
 * @param[out] levels Writable array of channels squared peak levels.
 */
void asig_server_peak_squared(const float *output, int frames, int channels, float *levels);

/**
 * @brief Average current channel levels with previous meter values.
 *
 * For each channel, replaces previous with (levels + previous) * 0.5.
 *
 * @param[in] levels Array of channels current levels.
 * @param[in,out] previous Array of channels previous levels, updated in place.
 * @param[in] channels Nonnegative number of channels.
 */
void asig_server_smooth_meter(const float *levels, float *previous, int channels);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_SERVER_H
