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

#include "sndfile_file.h"

#include <sndfile.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32

#include <windows.h>

#endif // _WIN32

/* Owned libsndfile object; library-specific storage never escapes this backend. */
typedef struct
{
    SNDFILE *file;
    int mode, failed;
} asig_sndfile_file;

int asig_sndfile_file_format_is_valid(const asig_soundfile_info *info)
{
    SF_INFO native = {0};
    native.samplerate = info->sample_rate;
    native.channels = info->channels;
    native.format = (int)info->format;

    return sf_format_check(&native);
}

static asig_status sndfile_close(asig_soundfile *self)
{
    asig_sndfile_file *state = self->handle;
    int error = sf_close(state->file) || state->failed;
    self->allocator.free(self->allocator.context, state);

    return error ? ASIG_IO_ERROR : ASIG_OK;
}

static asig_status sndfile_seek(asig_soundfile *self, int64_t offset, int origin, int64_t *position)
{
    asig_sndfile_file *state = self->handle;
    int64_t base = origin == SEEK_SET ? 0 : origin == SEEK_CUR ? sf_seek(state->file, 0, SEEK_CUR) : self->info.frames;
    if ((origin != SEEK_SET && origin != SEEK_CUR && origin != SEEK_END) || base < 0 ||
        (offset > 0 && base > INT64_MAX - offset) || (offset < 0 && base < INT64_MIN - offset))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    int64_t target = base + offset;
    if (target < 0 || target > self->info.frames)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    int64_t result = sf_seek(state->file, (sf_count_t)target, SEEK_SET);
    if (result < 0)
    {
        return ASIG_IO_ERROR;
    }

    if (position)
    {
        *position = result;
    }

    return ASIG_OK;
}

static asig_status sndfile_transfer(
    asig_soundfile *self,
    void *data,
    size_t frames,
    size_t *actual,
    int write,
    int wide
)
{
    asig_sndfile_file *state = self->handle;
    if ((write && state->mode != ASIG_SOUNDFILE_WRITE) || (!write && state->mode != ASIG_SOUNDFILE_READ))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    sf_count_t count;
    if (write)
    {
        count = wide ? sf_writef_double(state->file, data, (sf_count_t)frames) :
                       sf_writef_float(state->file, data, (sf_count_t)frames);
        sf_count_t position = sf_seek(state->file, 0, SEEK_CUR);
        if (position > self->info.frames)
        {
            self->info.frames = position;
        }
    }
    else
    {
        count = wide ? sf_readf_double(state->file, data, (sf_count_t)frames) :
                       sf_readf_float(state->file, data, (sf_count_t)frames);
    }

    if (count < 0)
    {
        return ASIG_IO_ERROR;
    }

    *actual = (size_t)count;

    asig_status status = sf_error(state->file) || (write && *actual != frames) ? ASIG_IO_ERROR : ASIG_OK;
    if (write && status != ASIG_OK)
    {
        state->failed = 1;
    }

    return status;
}

static asig_status sndfile_cues(asig_soundfile *self, uint64_t *offsets, size_t capacity, size_t *count)
{
    asig_sndfile_file *state = self->handle;
    uint32_t required = 0;
    *count = 0;
    if (!sf_command(state->file, SFC_GET_CUE_COUNT, &required, sizeof(required)))
    {
        return ASIG_OK;
    }

    *count = required;
    if (!offsets || required == 0)
    {
        return ASIG_OK;
    }

    size_t prefix = offsetof(SF_CUES, cue_points);
    if (capacity < required || required > (SIZE_MAX - prefix) / sizeof(SF_CUE_POINT) ||
        required > ((size_t)INT32_MAX - prefix) / sizeof(SF_CUE_POINT))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    size_t bytes = prefix + (size_t)required * sizeof(SF_CUE_POINT);
    unsigned char *buffer = self->allocator.alloc(self->allocator.context, bytes);
    if (!buffer)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memset(buffer, 0, bytes);
    memcpy(buffer, &required, sizeof(required));
    asig_status status = ASIG_OK;
    if (!sf_command(state->file, SFC_GET_CUE, buffer, (int)bytes))
    {
        status = ASIG_IO_ERROR;
    }
    else
    {
        uint32_t received;
        memcpy(&received, buffer, sizeof(received));
        if (received > required)
        {
            status = ASIG_MALFORMED_FILE;
        }
        else
        {
            const SF_CUE_POINT *points = (const SF_CUE_POINT *)(buffer + prefix);
            *count = received;
            for (size_t i = 0; i < received; i++)
            {
                offsets[i] = points[i].sample_offset;
                if (offsets[i] > (uint64_t)self->info.frames)
                {
                    status = ASIG_MALFORMED_FILE;
                    break;
                }
            }
        }
    }

    self->allocator.free(self->allocator.context, buffer);

    return status;
}

static asig_status sndfile_quality(asig_soundfile *self, double quality)
{
    asig_sndfile_file *state = self->handle;
    sf_command(state->file, SFC_SET_VBR_ENCODING_QUALITY, &quality, sizeof(quality));

    return ASIG_OK;
}

/* Cached private libsndfile operations. */
static const asig_soundfile_ops sndfile_ops = {
    sndfile_close, sndfile_seek, sndfile_transfer, sndfile_cues, sndfile_quality
};

asig_status asig_sndfile_file_open(asig_soundfile *self, const char *path, int mode)
{
    asig_sndfile_file *state = self->allocator.alloc(self->allocator.context, sizeof(*state));
    if (!state)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    SF_INFO info = {0};
    info.samplerate = self->info.sample_rate;
    info.channels = self->info.channels;
    info.format = (int)self->info.format;
#ifdef _WIN32
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    if (count <= 0)
    {
        self->allocator.free(self->allocator.context, state);
        return ASIG_INVALID_ARGUMENT;
    }

    wchar_t *wide = self->allocator.alloc(self->allocator.context, (size_t)count * sizeof(*wide));
    if (!wide)
    {
        self->allocator.free(self->allocator.context, state);
        return ASIG_OUT_OF_MEMORY;
    }

    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, count);
    state->file = sf_wchar_open(wide, mode, &info);
    self->allocator.free(self->allocator.context, wide);
#else
    state->file = sf_open(path, mode, &info);
#endif // _WIN32
    if (!state->file)
    {
        int error = sf_error(NULL);
        self->allocator.free(self->allocator.context, state);
        if (error == SF_ERR_UNRECOGNISED_FORMAT)
        {
            return ASIG_UNSUPPORTED_FORMAT;
        }

        return error == SF_ERR_MALFORMED_FILE ? ASIG_MALFORMED_FILE : ASIG_IO_ERROR;
    }

    if (mode == ASIG_SOUNDFILE_READ &&
        ((info.format & SF_FORMAT_TYPEMASK) == SF_FORMAT_WAV || (info.format & SF_FORMAT_TYPEMASK) == SF_FORMAT_WAVEX))
    {
        asig_soundfile probe = {0};
        probe.allocator = self->allocator;
        asig_status status = asig_wav_file_open(&probe, path, ASIG_SOUNDFILE_READ);
        if (status != ASIG_OK && status != ASIG_UNSUPPORTED_FORMAT)
        {
            sf_close(state->file);
            self->allocator.free(self->allocator.context, state);
            return status;
        }

        self->info.channel_mask = probe.info.channel_mask;
        asig_soundfile_close(&probe);
    }

    state->mode = mode;
    state->failed = 0;
    self->handle = state;
    self->ops = &sndfile_ops;
    self->info.frames = info.frames;
    self->info.sample_rate = info.samplerate;
    self->info.channels = info.channels;
    self->info.format = (uint32_t)info.format;
    self->info.seekable = info.seekable;

    asig_status status = asig_soundfile_init_transfer_limits(self);
    if (status != ASIG_OK)
    {
        asig_soundfile_close(self);
    }

    return status;
}

asig_status asig_sndfile_file_get_format(int index, int encoding, uint32_t *format, const char **name)
{
    int count = 0;
    sf_command(NULL, encoding ? SFC_GET_FORMAT_SUBTYPE_COUNT : SFC_GET_FORMAT_MAJOR_COUNT, &count, sizeof(count));
    if (index < 0 || index >= count)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    SF_FORMAT_INFO info = {0};
    info.format = index;
    sf_command(NULL, encoding ? SFC_GET_FORMAT_SUBTYPE : SFC_GET_FORMAT_MAJOR, &info, sizeof(info));
    if (format)
    {
        *format = (uint32_t)info.format;
    }

    if (name)
    {
        *name = info.name;
    }

    return ASIG_OK;
}
