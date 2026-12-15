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

/** @file soundfile.h
 * @brief Always-available frame-based soundfile reading and writing.
 *
 * PCM reads normalize to [-1,1); floating files retain their stored values.
 * The built-in integer WAV writer rounds using the current floating rounding mode,
 * saturates to the encoding range, and maps nonfinite values to zero. The libsndfile
 * backend retains its library conversion rules. File operations may block; callers
 * serialize access and handle all returned statuses, including finalization errors.
 */
#ifndef ASIG_SOUNDFILE_H
#define ASIG_SOUNDFILE_H

#include "allocator.h"
#include "asig_config.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Container and sample encoding identifiers; combine a container and encoding for writing. */
typedef enum
{
    ASIG_FORMAT_WAV = 0x010000,
    ASIG_FORMAT_AIFF = 0x020000,
    ASIG_FORMAT_AU = 0x030000,
    ASIG_FORMAT_RAW = 0x040000,
    ASIG_FORMAT_WAVEX = 0x130000,
    ASIG_FORMAT_SD2 = 0x160000,
    ASIG_FORMAT_FLAC = 0x170000,
    ASIG_FORMAT_CAF = 0x180000,
    ASIG_FORMAT_OGG = 0x200000,
    ASIG_FORMAT_RF64 = 0x220000,
    ASIG_FORMAT_PCM_S8 = 1,
    ASIG_FORMAT_PCM_16 = 2,
    ASIG_FORMAT_PCM_24 = 3,
    ASIG_FORMAT_PCM_32 = 4,
    ASIG_FORMAT_PCM_U8 = 5,
    ASIG_FORMAT_FLOAT = 6,
    ASIG_FORMAT_DOUBLE = 7,
    ASIG_FORMAT_ULAW = 0x10,
    ASIG_FORMAT_ALAW = 0x11,
    ASIG_FORMAT_VORBIS = 0x60,
    ASIG_FORMAT_TYPEMASK = 0x0fff0000,
    ASIG_FORMAT_SUBMASK = 0x0000ffff
} asig_soundfile_format;

/** @brief Read-only or new/truncating write access. */
typedef enum
{
    ASIG_SOUNDFILE_READ = 0x10,
    ASIG_SOUNDFILE_WRITE = 0x20
} asig_soundfile_mode;

/** @brief Soundfile metadata; frames counts complete multichannel frames, not sample items. */
typedef struct
{
    int64_t frames; /**< Complete frame count, or zero before writing. */
    int sample_rate; /**< Positive sample rate in Hz. */
    int channels; /**< Positive interleaved channel count. */
    uint32_t format; /**< Container/encoding identifier; library builds support additional identifiers. */
    int seekable; /**< Nonzero for seekable files. */
    uint32_t channel_mask; /**< WAV extensible channel mask when available, otherwise zero. */
} asig_soundfile_info;

/** @brief Opaque backend operations, private to the implementation. */
struct asig_soundfile_ops;

/**
 * @brief Reads and writes audio files through a common soundfile interface.
 *
 * Owned file handle; serialize access, treat fields as read-only and do not copy initialized storage.
 */
typedef struct
{
    asig_allocator allocator; /**< Copied allocator; its context remains host-owned. */
    void *handle; /**< Private owned backend file. */
    const struct asig_soundfile_ops *ops; /**< Cached backend dispatch. */
    asig_soundfile_info info; /**< Current metadata snapshot. */
    size_t float_max_frames; /**< Private cached float transfer limit, initialized on open. */
    size_t double_max_frames; /**< Private cached double transfer limit, initialized on open. */
    asig_status status; /**< Last operation status. */
} asig_soundfile;

/**
 * @brief Open an owned file with the selected backend; WAV support is always present.
 * @param self Zero/uninitialized/destroyed storage, safe to destroy after failure.
 * @param path NUL-terminated UTF-8 path; copied/consumed during open, not borrowed afterward.
 * @param mode READ or WRITE; validate format before a write truncates an existing file.
 * @param info Zero-initialized output metadata for read; requested rate/channels/format for write. RAW reads require
 * these fields.
 * @param allocator Copied callbacks or NULL for defaults; may point inside self. Keep context alive until close.
 * @return ASIG_OK or an argument, memory, unsupported-format, malformed-file, or I/O status.
 */
asig_status asig_soundfile_open(
    asig_soundfile *self,
    const char *path,
    asig_soundfile_mode mode,
    asig_soundfile_info *info,
    const asig_allocator *allocator
);

/**
 * @brief Finalize headers, flush and close the file; release all owned storage.
 * @param self Open, zero-initialized, failed or already closed storage; NULL is accepted.
 * @return ASIG_OK or ASIG_IO_ERROR for failed finalization/flush/close. Repeated close is safe.
 */
asig_status asig_soundfile_close(asig_soundfile *self);

/**
 * @brief Seek in complete frames with checked signed 64-bit positioning.
 * @param self Open seekable file.
 * @param offset Signed frame offset relative to origin.
 * @param origin SEEK_SET, SEEK_CUR or SEEK_END from stdio.h.
 * @param position Receives resulting frame position; may be NULL.
 * @return ASIG_OK or an invalid-argument/I/O status; positions outside the file are rejected for readers.
 */
asig_status asig_soundfile_seek(asig_soundfile *self, int64_t offset, int origin, int64_t *position);

/**
 * @brief Read interleaved frames as float samples without allocating asig storage.
 * @param self Open file in the matching access mode; I/O can block and backend internals may allocate.
 * @param samples Writable array with frames*info.channels elements; never NULL for nonzero frames.
 * @param frames Requested complete frames; capacity/product must fit size_t.
 * @param actual Receives actual complete frames transferred. Zero read at ordinary EOF is successful.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_IO_ERROR. Short/truncated data is reported separately from normal
 * EOF.
 */
asig_status asig_soundfile_read_float(asig_soundfile *self, float *samples, size_t frames, size_t *actual);

/**
 * @brief Write interleaved frames as float samples without allocating asig storage.
 * @param self Open file in the matching access mode; I/O can block and backend internals may allocate.
 * @param samples Borrowed array with frames*info.channels elements; never NULL for nonzero frames.
 * @param frames Requested complete frames; capacity/product must fit size_t.
 * @param actual Receives actual complete frames transferred. Zero read at ordinary EOF is successful.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_IO_ERROR. Short/truncated data is reported separately from normal
 * EOF.
 */
asig_status asig_soundfile_write_float(asig_soundfile *self, const float *samples, size_t frames, size_t *actual);

/**
 * @brief Read interleaved frames as double samples without allocating asig storage.
 * @param self Open file in the matching access mode; I/O can block and backend internals may allocate.
 * @param samples Writable array with frames*info.channels elements; never NULL for nonzero frames.
 * @param frames Requested complete frames; capacity/product must fit size_t.
 * @param actual Receives actual complete frames transferred. Zero read at ordinary EOF is successful.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_IO_ERROR. Short/truncated data is reported separately from normal
 * EOF.
 */
asig_status asig_soundfile_read_double(asig_soundfile *self, double *samples, size_t frames, size_t *actual);

/**
 * @brief Write interleaved frames as double samples without allocating asig storage.
 * @param self Open file in the matching access mode; I/O can block and backend internals may allocate.
 * @param samples Borrowed array with frames*info.channels elements; never NULL for nonzero frames.
 * @param frames Requested complete frames; capacity/product must fit size_t.
 * @param actual Receives actual complete frames transferred. Zero read at ordinary EOF is successful.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_IO_ERROR. Short/truncated data is reported separately from normal
 * EOF.
 */
asig_status asig_soundfile_write_double(asig_soundfile *self, const double *samples, size_t frames, size_t *actual);

/**
 * @brief Report whether libsndfile is the selected backend.
 * @return One for libsndfile, zero for the always-available built-in WAV backend.
 */
int asig_soundfile_has_sndfile(void);

/**
 * @brief Test a container/encoding/rate/channel combination without opening a file.
 * @param info Requested write configuration; NULL is invalid.
 * @return One when supported by the selected backend, otherwise zero.
 */
int asig_soundfile_format_is_valid(const asig_soundfile_info *info);

/**
 * @brief Query a backend format descriptor without restricting the library's supported formats.
 * @param index Nonnegative format index.
 * @param encoding Zero selects container formats; nonzero selects sample encodings.
 * @param format Receives a format identifier, or NULL to skip it.
 * @param name Receives a borrowed static description, or NULL to skip it; do not free it.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT when the index is exhausted/invalid.
 */
asig_status asig_soundfile_get_format(int index, int encoding, uint32_t *format, const char **name);

/**
 * @brief Retrieve cue frame offsets through either backend.
 * @param self Open reader.
 * @param offsets Caller-owned array of capacity positions, or NULL to query count.
 * @param capacity Array length in positions; insufficient capacity returns ASIG_INVALID_ARGUMENT.
 * @param count Receives the required position count.
 * @return ASIG_OK or an argument, allocation or I/O status. No cues is successful with zero count.
 */
asig_status asig_soundfile_get_cues(asig_soundfile *self, uint64_t *offsets, size_t capacity, size_t *count);

/**
 * @brief Apply optional compressed-encoding quality; WAV accepts this as a no-op.
 * @param self Open writer.
 * @param quality Finite quality setting in [0,1].
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT.
 */
asig_status asig_soundfile_set_quality(asig_soundfile *self, double quality);

/**
 * @brief Describe the last status without returning backend-owned transient memory.
 * @param self Open/closed file or NULL for a generic open error.
 * @return Borrowed static error description; never free it.
 */
const char *asig_soundfile_error(const asig_soundfile *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_SOUNDFILE_H
