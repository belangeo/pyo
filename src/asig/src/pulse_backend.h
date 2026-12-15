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
 * @file pulse_backend.h
 * @brief Optional PulseAudio playback and capture driver, independent of pyo.
 */

#ifndef ASIG_PULSE_BACKEND_H
#define ASIG_PULSE_BACKEND_H

#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Private PulseAudio connection, stream, buffer, and thread storage. */
typedef struct asig_pulse_state asig_pulse_state;

/**
 * @brief Optional callbacks copied by open and invoked on the PulseAudio mainloop thread.
 *
 * Keep context alive through close. Render must fill a complete configured block, without allocation
 * or blocking I/O. Callbacks may deactivate the driver but must never close it or destroy host state.
 */
typedef struct
{
    void *context; /**< Borrowed state passed unchanged to callbacks. */
    /**
     * @brief Override the default asig_server_process call.
     * @param context Borrowed host state.
     * @param input Borrowed interleaved capture samples, or NULL without capture; valid during this call only.
     * @param output Writable interleaved float output of buffer_size * nchnls samples; fill the entire array.
     */
    void (*render)(void *context, const asig_sample *input, float *output);
    /**
     * @brief Report connection/stream failure; schedule cleanup on the host control thread.
     * @param context Borrowed host state.
     * @note This callback must not close the driver. is_usable also reports the failure.
     */
    void (*unavailable)(void *context);
} asig_pulse_hooks;

/**
 * @brief Selects PulseAudio connection and stream settings.
 *
 * NULL server/sink/source names use PulseAudio defaults, including PULSE_SERVER, PULSE_SINK,
 * and PULSE_SOURCE. Device names are PulseAudio names, not PortAudio device indexes. PulseAudio
 * resamples to the configured rate. Capture is buffered and is not sample-locked to playback.
 *
 * Configuration copied by open; all strings are borrowed only during open.
 */
typedef struct
{
    const char *client_name; /**< Nonempty application name displayed by PulseAudio. */
    const char *server_name; /**< Server address, or NULL for the default; no daemon is spawned. */
    const char *sink_name; /**< Playback sink name, or NULL for the default sink. */
    const char *source_name; /**< Capture source name, or NULL for the default source. */
    int input_channels; /**< Nonnegative number of capture channels; zero disables capture. */
    int input_offset; /**< Nonnegative leading capture channels to skip, when capture is enabled. */
    int output_offset; /**< Nonnegative leading playback channels to silence. */
    asig_pulse_hooks hooks; /**< Copied callbacks; their context remains borrowed. */
} asig_pulse_config;

/**
 * @brief Streams audio between a renderer and a PulseAudio server.
 *
 * Zero initialize before opening; do not copy or move an open driver. The renderer, its streams, and
 * callback state remain borrowed. Renderer dimensions must stay fixed until close.
 * Close before destroying host state. Serialize control operations and do not
 * race close with status queries. Deactivate before editing DSP state; rendering itself is serialized by
 * the PulseAudio mainloop. There is no MIDI interface; pyo can use its separate PortMidi backend.
 *
 * PulseAudio driver owning a threaded mainloop, connection, streams, and fixed-size buffers.
 */
typedef struct
{
    asig_pulse_state *state; /**< Private owned state; hosts must not modify it. */
} asig_pulse;

/**
 * @brief Connect inactive playback/capture streams using an already configured renderer.
 *
 * The sample rate must be a positive integer supported by PulseAudio; each wire channel count including
 * offsets must be at most PA_CHANNELS_MAX (normally 32). The renderer's rate/block size are preserved.
 * All driver buffers are allocated here. Capture underruns are zero filled; overruns discard oldest samples.
 * Failure closes partial resources and leaves self safe to close or retry, without changing the renderer.
 * @param self Zero-initialized or closed driver storage.
 * @param server Borrowed initialized/configured renderer, which must outlive close.
 * @param config Connection settings, borrowed during this call; callbacks and scalar settings are copied.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, ASIG_OUT_OF_MEMORY, or ASIG_IO_ERROR on connection/stream failure.
 */
asig_status asig_pulse_open(asig_pulse *self, asig_server *server, const asig_pulse_config *config);

/**
 * @brief Uncork streams and begin rendering; repeated activation is safe.
 * @param self Open driver with fully initialized host state and processor graph.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT when closed, dimensions changed, or called from a callback;
 *     ASIG_IO_ERROR after connection/stream failure.
 */
asig_status asig_pulse_activate(asig_pulse *self);

/**
 * @brief Cork streams, discard queued playback, and wait for in-flight rendering.
 *
 * Called from a render callback, requests corking without waiting; host state must remain alive until
 * that callback returns. Normal control-thread calls wait until rendering has stopped. Restart discards
 * partially rendered blocks and locally buffered capture samples. Closed drivers are accepted.
 * @param self Driver storage, or NULL.
 * @return ASIG_OK, or ASIG_IO_ERROR after a stream operation fails.
 */
asig_status asig_pulse_deactivate(asig_pulse *self);

/**
 * @brief Stop callbacks and release all driver resources, preserving the borrowed renderer.
 * @param self Driver storage; NULL, zero state, and repeated calls are safe.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT from a driver callback (resources then remain owned).
 */
asig_status asig_pulse_close(asig_pulse *self);

/**
 * @brief Poll whether an open driver still has a usable server connection and streams.
 * @param self Driver storage, or NULL; may be queried concurrently with processing, but not close.
 * @return Nonzero when usable; zero when closed or failed. Failed drivers must be closed and reopened.
 */
int asig_pulse_is_usable(const asig_pulse *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_PULSE_BACKEND_H
