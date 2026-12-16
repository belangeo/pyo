/* SPDX-License-Identifier: ISC
 * Copyright (c) 2026 Olivier Belanger
 * Permission to use, copy, modify, and/or distribute this software for any purpose with or without fee is
 * hereby granted, provided that the above copyright notice and this permission notice appear in all copies.
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES WITH REGARD TO THIS SOFTWARE
 * INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE
 * FOR ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS
 * OF USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING
 * OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

/** @file asio_backend.h @brief Optional native Windows ASIO driver, independent of PortAudio. */
#ifndef ASIG_ASIO_BACKEND_H
#define ASIG_ASIO_BACKEND_H

#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Private worker, COM driver and planar hardware buffers. */
typedef struct asig_asio_state asig_asio_state;

/**
 * @brief Rendering hook on the driver callback thread; do not block or allocate.
 * @param context Borrowed host state, alive until close returns.
 * @param input Interleaved buffer_size * input_channels samples, or NULL without capture.
 * @param output Writable interleaved buffer_size * nchnls floats; fill the whole block.
 */
typedef void (*asig_asio_render_fn)(void *context, const asig_sample *input, float *output);

/**
 * @brief Settings copied during open; zero initialization selects the first registered driver.
 * Channel selector arrays are copied during open. Without selectors, offsets select contiguous channels.
 * Sample rate and block size are taken exactly from the server; unsupported values fail without clamping.
 */
typedef struct
{
    const char *driver; /**< UTF-8 driver CLSID from enumerate, or NULL for the first registered driver. */
    int input_channels; /**< Capture channels; zero disables capture. */
    int input_offset; /**< Nonnegative first capture channel, ignored with input selectors. */
    int output_offset; /**< Nonnegative first playback channel, ignored with output selectors. */
    const int *input_selectors; /**< Optional array of input_channels distinct hardware indexes. */
    const int *output_selectors; /**< Optional array of server nchnls distinct hardware indexes. */
    asig_asio_render_fn render; /**< Optional host renderer; NULL uses asig_server_process. */
    void *context; /**< Borrowed hook state, alive until close returns. */
} asig_asio_config;

/** @brief Hardware capabilities and negotiated stream settings; all frame counts are per channel. */
typedef struct
{
    long minimum_frames; /**< Minimum supported buffer frames. */
    long maximum_frames; /**< Maximum supported buffer frames. */
    long preferred_frames; /**< Driver's preferred buffer frames. */
    long granularity; /**< -1: powers of two; 0: fixed preferred size; positive: step from minimum. */
    long buffer_frames; /**< Actual hardware and DSP block size. */
    long input_latency; /**< Driver-reported capture latency in frames. */
    long output_latency; /**< Driver-reported playback latency in frames. */
    long input_channels; /**< Total hardware input channels, before routing. */
    long output_channels; /**< Total hardware output channels, before routing. */
    double sample_rate; /**< Actual clock rate in Hz; equals the configured server rate. */
    long error; /**< Most recent ASIO/Windows failure code; zero on success. */
} asig_asio_info;

/**
 * @brief Native driver with a dedicated STA worker owning all driver control calls.
 * Zero initialize, never copy an open driver, and serialize control calls. One native driver may be open
 * per library instance because ASIO callbacks have no owner argument. Borrowed renderer, streams and
 * hook state must outlive close; deactivate before editing the graph. Driver reset, clock change and
 * resync requests invalidate the stream; is_usable becomes false and close/reopen is required.
 * Available only in opt-in Windows builds using an externally supplied ASIO SDK.
 */
typedef struct
{
    asig_asio_state *state; /**< Private owning state. */
    long error; /**< Last open failure code, also available when open failed and state is NULL. */
} asig_asio;

/**
 * @brief Receive a registered driver on the caller's thread, without loading its DLL.
 * @param context Borrowed enumeration state.
 * @param id UTF-8 CLSID, borrowed only during the call.
 * @param name UTF-8 registry name, borrowed only during the call.
 * @return Nonzero to continue enumeration, zero to stop successfully.
 */
typedef int (*asig_asio_device_fn)(void *context, const char *id, const char *name);

/**
 * @brief Enumerate drivers registered for this process architecture in HKLM/SOFTWARE/ASIO.
 * @param callback Non-NULL visitor; no audio devices are opened.
 * @param context Borrowed visitor state.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_IO_ERROR; an absent registry key is an empty list.
 */
asig_status asig_asio_enumerate(asig_asio_device_fn callback, void *context);

/**
 * @brief Open inactive hardware at the server's exact rate and block size, without modifying the graph.
 * Server must be initialized/configured with no registered streams. Integer PCM 16/24/32, aligned integer
 * 16/18/20/24 in 32 bits, and IEEE float 32/64 are supported in either byte order; DSD is rejected.
 * Integer output clips/quantizes. Failure releases partial resources and leaves self retryable.
 * @param self Zero-initialized or closed driver.
 * @param server Borrowed configured renderer with fixed dimensions until close.
 * @param config Borrowed settings; selectors and driver ID are needed only during this call.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, ASIG_OUT_OF_MEMORY, ASIG_UNSUPPORTED_FORMAT or ASIG_IO_ERROR.
 */
asig_status asig_asio_open(asig_asio *self, asig_server *server, const asig_asio_config *config);

/**
 * @brief Start an open usable driver after graph initialization; repeated calls are safe.
 * @param self Open driver; must be called outside a driver callback.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for closed/changed dimensions or callback use, or ASIG_IO_ERROR.
 */
asig_status asig_asio_activate(asig_asio *self);

/**
 * @brief Stop and wait for rendering; a render callback requests deferred stop without waiting.
 * @param self Open/closed driver, or NULL; control calls wait for the worker.
 * @return ASIG_OK or ASIG_IO_ERROR after a driver stop failure.
 */
asig_status asig_asio_deactivate(asig_asio *self);

/**
 * @brief Stop, join the worker and release storage; repeated closes are safe.
 * @param self Open/closed driver, or NULL; must not be called from a driver callback.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT for callback use, leaving resources owned.
 */
asig_status asig_asio_close(asig_asio *self);

/**
 * @brief Read diagnostics, including after a reset or clock-change request.
 * @param self Open driver; serialize against close and other control calls.
 * @param info Writable result; no driver COM calls are made.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT for NULL/closed arguments.
 */
asig_status asig_asio_get_info(const asig_asio *self, asig_asio_info *info);

/**
 * @brief Show the manufacturer's control panel on the owning worker; may block until it closes.
 * @param self Open inactive driver; panel changes can require close/reopen.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for closed/active/callback use, or ASIG_IO_ERROR.
 */
asig_status asig_asio_control_panel(asig_asio *self);

/**
 * @brief Query whether an open driver has received a failure/reset/clock-change request.
 * @param self Driver, or NULL; do not overlap close.
 * @return Nonzero if usable, zero if closed or failed; never automatically switches device/rate.
 */
int asig_asio_is_usable(const asig_asio *self);

/**
 * @brief Identify this driver's realtime callback thread for safe host shutdown checks.
 * @param self Driver, or NULL; do not overlap close.
 * @return Nonzero during a driver callback, zero otherwise.
 */
int asig_asio_is_callback_thread(const asig_asio *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_ASIO_BACKEND_H
