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

/** @file sf_player.h
 * @brief Bounded multichannel streaming playback with raw completion pulses.
 */
#ifndef ASIG_SF_PLAYER_H
#define ASIG_SF_PLAYER_H

#include "soundfile.h"
#include "multi_output.h"
#include "interpolation.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Soundfile player.
 *
 * Reads audio data from a file using one of several available interpolation types. User can alter its
 * pitch with the `speed` control. The object takes care of sampling rate conversion to match the
 * processing sample rate setting.
 *
 * Owned disk-streaming producer; do not copy or move initialized storage.
 */
typedef struct
{
    asig_multi_output base; /**< Owned stable raw channel descriptors and scheduling. */
    asig_soundfile file; /**< Owned open file, closed only after borrowers disconnect. */
    double speed; /**< Scalar playback multiplier; negative reverses and zero emits silence. */
    const asig_stream *speed_stream; /**< Borrowed block-rate control; samples its first value. */
    asig_sample sr_scale; /**< Source/processing sample-rate ratio in sample precision. */
    asig_sample start_pos; /**< Configured loop/start offset in source frames. */
    double pointer_pos; /**< Current playback position in source frames. */
    int loop; /**< Nonzero enables looping. */
    int init; /**< Reverse startup suppression flag. */
    int interp; /**< Normalized interpolation selector 1 through 4. */
    asig_interpolation_fn interpolate; /**< Cached interpolation callback. */
    asig_sample *triggers; /**< Owned raw completion block. */
    asig_stream completion; /**< Stable nonscheduled completion descriptor. */
    asig_sample *cache; /**< Owned bounded interleaved read cache. */
    int64_t cache_start; /**< First cached source frame, or -1 when invalid. */
    size_t cache_frames; /**< Number of initialized cached frames. */
    asig_status last_status; /**< Last disk processing status. */
} asig_sf_player;

/**
 * @brief Initialize an inactive producer, open its file and prepare bounded storage.
 * @param self Uninitialized/destroyed storage; failure is safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive processing block length.
 * @param path UTF-8 path copied/consumed during open; readable seekable file with 1 through 2^53-1 frames.
 * @param allocator Copied callbacks or NULL for defaults; context must outlive self and may point inside self.
 * @return ASIG_OK or argument, allocation, unsupported-format, malformed-file or I/O error.
 */
asig_status asig_sf_player_init(
    asig_sf_player *self,
    double sample_rate,
    int frames,
    const char *path,
    const asig_allocator *allocator
);

/**
 * @brief Initialize using effective server configuration without registering.
 * @param self Uninitialized/destroyed storage.
 * @param server Initialized server whose effective configuration is copied.
 * @param path Readable seekable UTF-8 soundfile path.
 * @param allocator Copied callbacks or NULL for defaults; context outlives self.
 * @return Same status and cleanup guarantees as init.
 */
asig_status asig_sf_player_init_from_server(
    asig_sf_player *self,
    const asig_server *server,
    const char *path,
    const asig_allocator *allocator
);

/**
 * @brief Unregister, close and release all owned storage.
 * @param self Initialized, zero-initialized or destroyed storage; NULL accepted.
 * Disconnect channel/completion borrowers first. Repeated destruction is safe.
 */
void asig_sf_player_destroy(asig_sf_player *self);

/**
 * @brief Decode one block once for all channels and clear/write completion.
 * @param self Initialized producer; serialize all access and retain connected control/file owners.
 * @return ASIG_OK or I/O status. Disk operations may block/allocate internally; asig processing allocates no storage.
 * Invalid audio speed emits zero without advancing. Completion pulses appear at index zero of a block that crosses a
 * boundary.
 */
asig_status asig_sf_player_process(asig_sf_player *self);

/**
 * @brief Reset playback to the configured offset without changing scheduling.
 * @param self Initialized producer.
 * Also resets reverse-start suppression; stop preserves position.
 */
void asig_sf_player_reset(asig_sf_player *self);

/**
 * @brief Reset and start native processing without audio routing.
 * @param self Initialized producer.
 * Register this producer before channel views; views are independently scheduled.
 */
void asig_sf_player_play(asig_sf_player *self);

/**
 * @brief Stop scheduling and clear all raw channel/completion buffers.
 * @param self Initialized producer.
 * Does not close the file or change playback position.
 */
void asig_sf_player_stop(asig_sf_player *self);

/**
 * @brief Prepare a replacement before closing the old file.
 * @param self Initialized producer; serialize with processing.
 * @param path Readable UTF-8 path with the same channel count; resets offset/position on success.
 * @return ASIG_OK or open/configuration error; failure preserves the current file and state. Descriptor addresses
 * remain stable.
 */
asig_status asig_sf_player_set_sound(asig_sf_player *self, const char *path);

/**
 * @brief Set a finite scalar speed and disconnect its audio source.
 * @param self Initialized producer.
 * @param value Finite multiplier; zero emits silence and negative values reverse.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failed edits preserve the setting.
 */
asig_status asig_sf_player_set_speed(asig_sf_player *self, double value);

/**
 * @brief Borrow an audio source as a first-sample-per-block speed control.
 * @param self Initialized producer.
 * @param source Live stream with at least base.bufsize samples, kept alive while connected.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the connection.
 */
asig_status asig_sf_player_set_speed_stream(asig_sf_player *self, const asig_stream *source);

/**
 * @brief Configure start/loop offset without seeking current playback.
 * @param self Initialized producer.
 * @param seconds Finite time in seconds; finite out-of-range offsets reset to zero.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT.
 */
asig_status asig_sf_player_set_offset(asig_sf_player *self, double seconds);

/**
 * @brief Select a cached interpolation callback.
 * @param self Initialized producer.
 * @param mode 0 through 4; zero normalizes to linear.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the old callback.
 */
asig_status asig_sf_player_set_interp(asig_sf_player *self, int mode);

/**
 * @brief Enable or disable looping without resetting position.
 * @param self Initialized producer.
 * @param enabled Zero disables looping; nonzero enables it.
 * Changes apply at the next processed block.
 */
void asig_sf_player_set_loop(asig_sf_player *self, int enabled);

/**
 * @brief Borrow raw completion without consuming or rerunning the producer.
 * @param self Initialized producer kept alive until borrowers disconnect.
 * @return Stable nonscheduled descriptor valid until destruction.
 */
const asig_stream * asig_sf_player_get_completion(asig_sf_player *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_SF_PLAYER_H
