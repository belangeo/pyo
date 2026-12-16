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
 * @file portaudio_backend.h
 * @brief Optional PortAudio audio driver and device discovery.
 */
#ifndef ASIG_PORTAUDIO_BACKEND_H
#define ASIG_PORTAUDIO_BACKEND_H

#include "server.h"

#include <portaudio.h>

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Private PortAudio stream and conversion buffers. */
typedef struct asig_portaudio_state asig_portaudio_state;

/**
 * @brief Optional host rendering callback, invoked on the audio callback thread.
 * @param context Borrowed host state, alive until close.
 * @param input Interleaved capture samples, or NULL without capture; valid only during the call.
 * @param output Interleaved float output, containing buffer_size * nchnls writable samples.
 * @note Fill the entire output block without allocation or blocking. Deactivation from this callback
 *     requests completion after the block; closing/destroying host state must wait for the control thread.
 */
typedef void (*asig_portaudio_render_fn)(void *context, const asig_sample *input, float *output);

/**
 * @brief Selects PortAudio devices and audio rendering options.
 *
 * PortAudio device selection and rendering options, copied by open.
 *
 * Zero initialize and set input_device/output_device to -1 for system defaults. Sample rate, output
 * channel count, and block size come from the configured server. Offsets select leading device channels.
 */
typedef struct
{
    int input_device; /**< PortAudio device index, or -1 for default input. */
    int output_device; /**< PortAudio device index, or -1 for default output. */
    int input_channels; /**< Capture channel count; zero disables capture. */
    int input_offset; /**< Nonnegative leading capture channels to skip. */
    int output_offset; /**< Nonnegative leading playback channels to silence. */
    int clamp_channels; /**< Nonzero reduces unavailable channels and clears offsets on non-ASIO hosts only. */
    int prefer_alsa_device_zero; /**< Nonzero to select ALSA device zero when both device IDs are default. */
    asig_portaudio_render_fn render; /**< Optional override; NULL calls asig_server_process. */
    void *context; /**< Borrowed rendering state, alive until close. */
    PaHostApiTypeId required_host; /**< Zero accepts any host; otherwise defaults/explicit devices must use this API. */
    const int *input_selectors; /**< ASIO-only input_channels indexes, copied during open; input_offset must be zero. */
    const int *output_selectors; /**< ASIO-only nchnls indexes, copied during open; output_offset must be zero. */
} asig_portaudio_config;

/**
 * @brief Streams audio between a renderer and PortAudio devices.
 *
 * Zero initialize before open; do not copy/move initialized state. Server, registered processors, and
 * callback state remain borrowed and must outlive close. Serialize control operations. Deactivate before
 * editing DSP state; server dimensions must stay fixed until close. Device callbacks render fixed blocks.
 *
 * PortAudio driver owning its stream, library lease, and conversion buffers.
 */
typedef struct
{
    asig_portaudio_state *state; /**< Private owned state; hosts must not change it. */
} asig_portaudio;

/**
 * @brief Acquire a thread-safe library initialization lease for device/host queries.
 * @return paNoError, or a PortAudio initialization error. Each success requires one release.
 * @note Drivers acquire their own leases. Query results remain borrowed until the caller releases its lease.
 */
PaError asig_portaudio_acquire(void);

/**
 * @brief Release one query/driver lease, without terminating other active users.
 * @return paNoError, a termination error, or paNotInitialized when no lease exists.
 */
PaError asig_portaudio_release(void);

/** @brief Get the PortAudio version number without initialization. @return PortAudio version number. */
int asig_portaudio_version(void);
/** @brief Get static version text without initialization. @return Borrowed static UTF-8 version string. */
const char *asig_portaudio_version_text(void);
/** @brief Count devices under an acquired lease. @return Device count, or a negative PortAudio error. */
int asig_portaudio_device_count(void);
/** @brief Count host APIs under an acquired lease. @return Host count, or a negative PortAudio error. */
int asig_portaudio_host_count(void);
/** @brief Get default host under a lease. @return Host index, or a negative PortAudio error. */
int asig_portaudio_default_host(void);
/** @brief Get default capture device under a lease. @return Device index, or paNoDevice if none exists. */
int asig_portaudio_default_input(void);
/** @brief Get default playback device under a lease. @return Device index, or paNoDevice if none exists. */
int asig_portaudio_default_output(void);
/**
 * @brief Inspect a device under an acquired lease.
 * @param device Device index from device_count.
 * @return Borrowed library descriptor, valid until lease release, or NULL for an invalid index.
 */
const PaDeviceInfo *asig_portaudio_device_info(int device);
/**
 * @brief Inspect a host API under an acquired lease.
 * @param host Host index from host_count.
 * @return Borrowed library descriptor, valid until lease release, or NULL for an invalid index.
 */
const PaHostApiInfo *asig_portaudio_host_info(int host);
/**
 * @brief Describe a PortAudio error without initialization.
 * @param error PortAudio error code.
 * @return Borrowed static error string.
 */
const char *asig_portaudio_error_text(PaError error);

/**
 * @brief Report whether this backend was linked with PortAudio's ASIO extensions.
 * @return Nonzero when extensions are built; driver availability still requires host/device discovery.
 */
int asig_portaudio_has_asio(void);

/**
 * @brief Identify a rendering callback so hosts can defer destruction safely.
 * @param self Open/closed driver, or NULL; do not overlap close.
 * @return Nonzero during this driver's render hook, zero otherwise.
 */
int asig_portaudio_is_callback_thread(const asig_portaudio *self);

/**
 * @brief Query ASIO hardware buffer constraints without opening a stream, under an acquired lease.
 * @param device ASIO PortAudio device index.
 * @param minimum Writable minimum buffer frames.
 * @param maximum Writable maximum buffer frames.
 * @param preferred Writable preferred buffer frames.
 * @param granularity Writable step size; -1 means powers of two, zero means fixed preferred size.
 * @return paNoError or a PortAudio error; paIncompatibleHostApiSpecificStreamInfo if extensions are absent.
 */
PaError asig_portaudio_asio_buffer_sizes(int device, long *minimum, long *maximum, long *preferred, long *granularity);

/**
 * @brief Query an ASIO hardware channel name under an acquired lease.
 * @param device ASIO PortAudio device index.
 * @param input Nonzero for capture, zero for playback.
 * @param channel Nonnegative hardware channel index.
 * @param name Writable borrowed string pointer, valid until lease release; unchanged on failure.
 * @return paNoError or a PortAudio error; absent extensions return paIncompatibleHostApiSpecificStreamInfo.
 */
PaError asig_portaudio_asio_channel_name(int device, int input, int channel, const char **name);

/**
 * @brief Open an inactive device stream and allocate conversion buffers.
 *
 * The renderer must be initialized/configured with an empty registry. Default devices and available
 * channels are resolved before processors are initialized. ASIO uses planar callbacks; other hosts use
 * interleaved float callbacks. ASIO duplex requires one device, rejects channel clamping, and supports
 * optional distinct hardware selectors when the ASIO extensions are linked. Capture/playback must share
 * a host; unsupported formats and a negotiated rate different from the server rate fail without resampling.
 * With clamp_channels on non-ASIO hosts, success may reconfigure the renderer's output channel
 * count; a later open failure may leave that negotiated count in place. Other failures clean partial
 * resources and leave self safe to close/retry. Input NULL blocks are zero-filled; unused outputs are silent.
 * @param self Zero-initialized or closed driver.
 * @param server Borrowed renderer, alive until close.
 * @param config Device selection and host hooks, borrowed during this call and copied.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, ASIG_OUT_OF_MEMORY, or ASIG_IO_ERROR on device/library failure.
 */
asig_status asig_portaudio_open(asig_portaudio *self, asig_server *server, const asig_portaudio_config *config);
/**
 * @brief Obtain negotiated device IDs, channel counts, offsets, and copied host hooks.
 * @param self Open driver.
 * @param config Writable result; context remains borrowed and selector pointers are valid only until close.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT for closed/NULL arguments.
 */
asig_status asig_portaudio_get_config(const asig_portaudio *self, asig_portaudio_config *config);
/**
 * @brief Start/restart the device stream after processor initialization.
 * @param self Open driver; call from the control thread.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for closed/changed dimensions or callback use, or ASIG_IO_ERROR.
 */
asig_status asig_portaudio_activate(asig_portaudio *self);
/**
 * @brief Abort playback and wait for the callback; callback-thread calls request block completion instead.
 * @param self Driver storage; NULL/closed storage is accepted.
 * @return ASIG_OK, or ASIG_IO_ERROR if stream abortion fails.
 */
asig_status asig_portaudio_deactivate(asig_portaudio *self);
/**
 * @brief Stop/close the stream and release driver storage and its lease.
 * @param self Driver storage; NULL/closed storage and repeated calls are accepted.
 * @return ASIG_OK, ASIG_IO_ERROR after cleanup failure, or ASIG_INVALID_ARGUMENT inside a callback.
 */
asig_status asig_portaudio_close(asig_portaudio *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_PORTAUDIO_BACKEND_H
