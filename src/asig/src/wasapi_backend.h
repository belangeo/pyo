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

/** @file wasapi_backend.h @brief Native Windows shared/exclusive audio playback and capture. */
#ifndef ASIG_WASAPI_BACKEND_H
#define ASIG_WASAPI_BACKEND_H

#include "server.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Windows audio session sharing policy; exclusive failure never falls back to shared mode. */
typedef enum
{
    ASIG_WASAPI_SHARED = 0, /**< Mix with other applications; Windows may convert the stream format. */
    ASIG_WASAPI_EXCLUSIVE = 1 /**< Require a native device format at the server rate, bypassing the mixer. */
} asig_wasapi_mode;

/** @brief Private COM objects, worker thread, device buffers, and block adapters. */
typedef struct asig_wasapi_state asig_wasapi_state;

/**
 * @brief Optional host hooks copied during open and called on the audio worker thread.
 * Keep context alive until close returns. Callbacks must not allocate or block. They may deactivate,
 * but must not activate, close, or destroy the driver or renderer. Schedule cleanup on a control thread.
 */
typedef struct
{
    void *context; /**< Borrowed host state passed unchanged to both callbacks. */
    /**
     * @brief Override asig_server_process for one complete DSP block.
     * @param context Borrowed host state.
     * @param input Borrowed interleaved buffer_size * input_channels samples, or NULL without capture.
     * @param output Writable interleaved buffer_size * nchnls floats; fill every sample during this call.
     */
    void (*render)(void *context, const asig_sample *input, float *output);
    /**
     * @brief Report a failed or invalidated device once; no automatic device switching occurs.
     * @param context Borrowed host state; arrange close/reopen from the host control thread.
     */
    void (*unavailable)(void *context);
} asig_wasapi_hooks;

/**
 * @brief Settings copied by open; zero initialization selects shared output on the default device.
 * Endpoint IDs are UTF-8 strings returned by enumerate, independently of PortAudio device indexes.
 * Strings are borrowed only during open. Playback and capture share the server rate, but independent
 * devices need not share a clock: capture underruns insert silence and overruns drop oldest frames.
 */
typedef struct
{
    asig_wasapi_mode mode; /**< Shared or exclusive, applied to playback and enabled capture. */
    const char *output_device; /**< Playback endpoint ID, or NULL for the default multimedia endpoint. */
    const char *input_device; /**< Capture endpoint ID, or NULL for the default multimedia endpoint. */
    unsigned int period_frames; /**< Desired device period in frames; zero selects the minimum supported period. */
    int input_channels; /**< Number of capture channels; zero disables capture, independent of output channels. */
    int input_offset; /**< Nonnegative leading capture channels to skip; ignored when capture is disabled. */
    int output_offset; /**< Nonnegative leading physical playback channels to silence. */
    asig_wasapi_hooks hooks; /**< Optional host rendering/failure callbacks with borrowed context. */
} asig_wasapi_config;

/**
 * @brief Open stream diagnostics, available without modifying the renderer.
 * Device periods describe Windows scheduling, independently of the DSP block size. Reported exclusive
 * formats are the native formats used without resampling, mixer gain, or dithering by this backend.
 * Float DSP output is quantized/clipped when a device requires integer PCM; that is not a promise of
 * bit-identical playback for arbitrary source material or downstream device processing.
 */
typedef struct
{
    asig_wasapi_mode mode; /**< Actual sharing mode. */
    unsigned int period_frames; /**< Playback engine period, rounded to the supported hardware granularity. */
    unsigned int buffer_frames; /**< Actual playback endpoint buffer size in frames. */
    unsigned int sample_rate; /**< Unchanged renderer sample rate in Hz. */
    int bits_per_sample; /**< Playback sample container size in bits: 16, 24, or 32. */
    int valid_bits; /**< Significant PCM bits, or 32 for IEEE float. */
    int floating_point; /**< Nonzero for IEEE float; zero for signed integer PCM. */
    int low_latency_shared; /**< Nonzero when IAudioClient3 initialized the playback stream. */
    int32_t error; /**< Most recent failing Windows HRESULT, or zero; retained until close. */
} asig_wasapi_info;

/**
 * @brief An owning native WASAPI driver with a dedicated COM-initialized MMCSS worker thread.
 * Zero initialize before open. Do not copy/move an open driver. Renderer dimensions, streams, allocator,
 * and hook state must outlive close. Serialize control calls and close/status queries. Deactivate before
 * graph edits. The worker handles all device COM calls, event-driven audio, and resource teardown.
 * No PortAudio, Python, or third-party runtime is required. Available only in Windows builds.
 */
typedef struct
{
    asig_wasapi_state *state; /**< Private owned state; callers must not modify it. */
} asig_wasapi;

/**
 * @brief Open inactive playback and optional capture for an initialized/configured server.
 * All audio storage is allocated before activation. The positive integer server rate and DSP block size
 * are preserved. Shared mode tries IAudioClient3 with a supported period, then legacy shared WASAPI with
 * Windows format conversion. Exclusive mode requires a supported float/PCM format at exactly that rate;
 * unsupported formats, device-in-use, or denied exclusive access fail without changing mode or rate.
 * A requested period is rounded up to an allowed period; get_info reports the actual playback period.
 * Failure releases partial resources and leaves self closed and retryable. This call may block on Windows.
 * @param self Zero-initialized or closed storage.
 * @param server Borrowed initialized/configured renderer, alive with fixed dimensions through close.
 * @param config Settings borrowed during the call; channel counts plus offsets must be between 1 and 32.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, ASIG_OUT_OF_MEMORY, ASIG_UNSUPPORTED_FORMAT, or ASIG_IO_ERROR.
 */
asig_status asig_wasapi_open(asig_wasapi *self, asig_server *server, const asig_wasapi_config *config);

/**
 * @brief Prime playback and start event-driven rendering; repeated activation is safe.
 * @param self Open usable driver with a fully initialized graph and unchanged renderer dimensions.
 * @return ASIG_OK; ASIG_INVALID_ARGUMENT when closed, reconfigured, or called from a callback;
 *     ASIG_IO_ERROR after device failure.
 */
asig_status asig_wasapi_activate(asig_wasapi *self);

/**
 * @brief Stop and reset both endpoints, discard queued audio, and wait for in-flight rendering.
 * A render/failure callback requests stopping without waiting; borrowed state must survive its return.
 * Normal control calls wait for the worker; restart discards partial output and buffered capture.
 * @param self Open/closed storage, or NULL.
 * @return ASIG_OK, or ASIG_IO_ERROR when a Windows stop/reset operation fails.
 */
asig_status asig_wasapi_deactivate(asig_wasapi *self);

/**
 * @brief Stop, join the worker, and release all resources without destroying the borrowed renderer.
 * @param self Storage, or NULL; zero state and repeated closes are safe.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT inside a callback, leaving resources owned.
 */
asig_status asig_wasapi_close(asig_wasapi *self);

/**
 * @brief Check whether a driver is open without a reported device failure.
 * @param self Storage, or NULL; queries may overlap rendering, but never close.
 * @return Nonzero when usable, zero when closed or failed; failed drivers require close/reopen.
 */
int asig_wasapi_is_usable(const asig_wasapi *self);

/**
 * @brief Identify the driver's COM/audio worker, including render and failure callbacks.
 * @param self Open/closed storage, or NULL; do not race this query with close.
 * @return Nonzero on that driver's worker thread, zero otherwise; hosts can reject unsafe destruction.
 */
int asig_wasapi_is_callback_thread(const asig_wasapi *self);

/**
 * @brief Read stream diagnostics without calling the Windows audio interfaces.
 * @param self Open storage; may be inactive or failed, but must not be closing.
 * @param info Destination for a copied diagnostic snapshot; unchanged on invalid arguments.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT when closed or either pointer is NULL.
 */
asig_status asig_wasapi_get_info(const asig_wasapi *self, asig_wasapi_info *info);

/**
 * @brief Visit a borrowed active endpoint description during enumeration.
 * @param object Borrowed caller state.
 * @param id UTF-8 endpoint ID, valid only for this callback; copy it to retain it.
 * @param name UTF-8 friendly name, valid only for this callback.
 * @param is_default Nonzero for the default multimedia endpoint in the selected direction.
 * @return Nonzero to continue enumeration, zero to stop successfully.
 */
typedef int (*asig_wasapi_device_fn)(void *object, const char *id, const char *name, int is_default);

/**
 * @brief Enumerate active native Windows endpoints on the calling control thread.
 * COM initialization is balanced on return and an existing COM apartment is respected. This function
 * allocates temporary storage and is unsuitable for an audio callback; an empty device list is valid.
 * @param input Nonzero to enumerate capture devices, zero for playback devices.
 * @param visit Required visitor; strings are borrowed only during each invocation.
 * @param object Borrowed state passed to visit, possibly NULL.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for a NULL visitor, ASIG_OUT_OF_MEMORY, or ASIG_IO_ERROR.
 */
asig_status asig_wasapi_enumerate(int input, asig_wasapi_device_fn visit, void *object);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_WASAPI_BACKEND_H
