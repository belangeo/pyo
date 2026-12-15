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

/* Private backend dispatch shared only by file implementations. */
#ifndef ASIG_SOUNDFILE_INTERNAL_H
#define ASIG_SOUNDFILE_INTERNAL_H

#include "soundfile.h"

/* Private owned backend operations; counts are frames and buffers are interleaved. */
typedef struct asig_soundfile_ops
{
    asig_status (*close)(asig_soundfile *self);
    asig_status (*seek)(asig_soundfile *self, int64_t offset, int origin, int64_t *position);
    asig_status (*transfer)(asig_soundfile *self, void *samples, size_t frames, size_t *actual, int write, int wide);
    asig_status (*cues)(asig_soundfile *self, uint64_t *offsets, size_t capacity, size_t *count);
    asig_status (*quality)(asig_soundfile *self, double quality);
} asig_soundfile_ops;

/* Validate opened metadata and cache byte-size and signed frame-count limits. */
asig_status asig_soundfile_init_transfer_limits(asig_soundfile *self);

/* Backend-specific opening, validation and enumeration, never installed. */
asig_status asig_wav_file_open(
    asig_soundfile *self,
    const char *path,
    int mode);
int asig_wav_file_format_is_valid(const asig_soundfile_info *info);
asig_status asig_wav_file_get_format(int index,
    int encoding,
    uint32_t *format,
    const char **name
);
#if ASIG_HAS_SNDFILE
asig_status asig_sndfile_file_open(
    asig_soundfile *self,
    const char *path,
    int mode);
int asig_sndfile_file_format_is_valid(const asig_soundfile_info *info);
asig_status asig_sndfile_file_get_format(int index,
    int encoding,
    uint32_t *format,
    const char **name
);
#endif // ASIG_HAS_SNDFILE

#endif // ASIG_SOUNDFILE_INTERNAL_H
