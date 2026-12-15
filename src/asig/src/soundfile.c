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

#include "soundfile_internal.h"

#include <math.h>
#include <string.h>

asig_status asig_soundfile_init_transfer_limits(asig_soundfile *self)
{
    if (self->info.channels <= 0)
    {
        return ASIG_MALFORMED_FILE;
    }

    self->float_max_frames = SIZE_MAX / (size_t)self->info.channels / sizeof(float);
    self->double_max_frames = SIZE_MAX / (size_t)self->info.channels / sizeof(double);
    if ((uintmax_t)self->float_max_frames > INT64_MAX)
    {
        self->float_max_frames = (size_t)INT64_MAX;
    }

    if ((uintmax_t)self->double_max_frames > INT64_MAX)
    {
        self->double_max_frames = (size_t)INT64_MAX;
    }

    return ASIG_OK;
}

asig_status asig_soundfile_open(
    asig_soundfile *self,
    const char *path,
    asig_soundfile_mode mode,
    asig_soundfile_info *info,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    self->allocator = selected;
    if (!path || !*path || !info || !asig_allocator_is_valid(&self->allocator) ||
        (mode != ASIG_SOUNDFILE_READ && mode != ASIG_SOUNDFILE_WRITE))
    {
        self->status = ASIG_INVALID_ARGUMENT;
        return self->status;
    }

    self->info = *info;
    if (mode == ASIG_SOUNDFILE_WRITE && !asig_soundfile_format_is_valid(info))
    {
        self->status = ASIG_UNSUPPORTED_FORMAT;
        return self->status;
    }

#if ASIG_HAS_SNDFILE
    self->status = asig_sndfile_file_open(self, path, mode);
#else
    self->status = asig_wav_file_open(self, path, mode);
#endif // ASIG_HAS_SNDFILE

    if (self->status == ASIG_OK)
    {
        *info = self->info;
    }

    return self->status;
}

asig_status asig_soundfile_close(asig_soundfile *self)
{
    if (!self || !self->handle)
    {
        return ASIG_OK;
    }

    asig_status status = self->ops->close(self);
    self->handle = NULL;
    self->ops = NULL;
    self->status = status;

    return status;
}

asig_status asig_soundfile_seek(asig_soundfile *self, int64_t offset, int origin, int64_t *position)
{
    if (!self || !self->handle)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->status = self->ops->seek(self, offset, origin, position);

    return self->status;
}

static asig_status transfer(asig_soundfile *self, void *data, size_t frames, size_t *actual, int write, int wide)
{
    if (actual)
    {
        *actual = 0;
    }

    if (!self || !self->handle || !actual || (!data && frames) ||
        frames > (wide ? self->double_max_frames : self->float_max_frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->status = self->ops->transfer(self, data, frames, actual, write, wide);

    return self->status;
}

asig_status asig_soundfile_read_float(asig_soundfile *self, float *samples, size_t frames, size_t *actual)
{
    return transfer(self, (void *)samples, frames, actual, 0, 0);
}

asig_status asig_soundfile_write_float(asig_soundfile *self, const float *samples, size_t frames, size_t *actual)
{
    return transfer(self, (void *)samples, frames, actual, 1, 0);
}

asig_status asig_soundfile_read_double(asig_soundfile *self, double *samples, size_t frames, size_t *actual)
{
    return transfer(self, (void *)samples, frames, actual, 0, 1);
}

asig_status asig_soundfile_write_double(asig_soundfile *self, const double *samples, size_t frames, size_t *actual)
{
    return transfer(self, (void *)samples, frames, actual, 1, 1);
}

int asig_soundfile_has_sndfile(void)
{
    return ASIG_HAS_SNDFILE;
}

int asig_soundfile_format_is_valid(const asig_soundfile_info *info)
{
    if (!info || info->sample_rate <= 0 || info->channels <= 0 || info->channels > 65535)
    {
        return 0;
    }

#if ASIG_HAS_SNDFILE
    return asig_sndfile_file_format_is_valid(info);
#else
    return asig_wav_file_format_is_valid(info);
#endif // ASIG_HAS_SNDFILE
}

asig_status asig_soundfile_get_format(int index, int encoding, uint32_t *format, const char **name)
{
#if ASIG_HAS_SNDFILE
    return asig_sndfile_file_get_format(index, encoding, format, name);
#else
    return asig_wav_file_get_format(index, encoding, format, name);
#endif // ASIG_HAS_SNDFILE
}

asig_status asig_soundfile_get_cues(asig_soundfile *self, uint64_t *offsets, size_t capacity, size_t *count)
{
    if (!self || !self->handle || !count)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    return self->ops->cues(self, offsets, capacity, count);
}

asig_status asig_soundfile_set_quality(asig_soundfile *self, double quality)
{
    if (!self || !self->handle || !isfinite(quality) || quality < 0 || quality > 1)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    return self->ops->quality(self, quality);
}

const char *asig_soundfile_error(const asig_soundfile *self)
{
    asig_status status = self ? self->status : ASIG_IO_ERROR;
    switch (status)
    {
        case ASIG_OK:
            return "No soundfile error";
        case ASIG_UNSUPPORTED_FORMAT:
            return "Unsupported soundfile container or encoding (WAV-only without libsndfile)";
        case ASIG_MALFORMED_FILE:
            return "Malformed or truncated soundfile";
        case ASIG_OUT_OF_MEMORY:
            return "Soundfile allocation failed";
        case ASIG_INVALID_ARGUMENT:
            return "Invalid soundfile argument";
        default:
            return "Soundfile I/O operation failed";
    }
}
