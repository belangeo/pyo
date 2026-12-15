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

/* Enable 64-bit seek/tell declarations before including system headers. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#define _FILE_OFFSET_BITS 64
#endif // _WIN32

#include "wav_file.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32

#include <windows.h>

#endif // _WIN32

/* Owned seekable WAV file and validated data/cue regions. */
typedef struct
{
    FILE *file;
    int mode, bits, bytes, floating, failed;
    int64_t position;
    uint64_t data_start, data_bytes, cue_start;
    uint32_t cue_count;
} asig_wav_file;

static int seek_bytes(FILE *file, uint64_t offset)
{
    if (offset > INT64_MAX)
    {
        return 0;
    }

#ifdef _WIN32
    return _fseeki64(file, (int64_t)offset, SEEK_SET) == 0;
#else
    return fseeko(file, (off_t)offset, SEEK_SET) == 0;
#endif // _WIN32
}

static int64_t tell_bytes(FILE *file)
{
#ifdef _WIN32
    return _ftelli64(file);
#else
    return (int64_t)ftello(file);
#endif // _WIN32
}

static FILE *open_path(asig_soundfile *self, const char *path, int write)
{
#ifdef _WIN32
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    if (count <= 0)
    {
        self->status = ASIG_INVALID_ARGUMENT;
        return NULL;
    }

    wchar_t *wide = self->allocator.alloc(self->allocator.context, (size_t)count * sizeof(*wide));
    if (!wide)
    {
        self->status = ASIG_OUT_OF_MEMORY;
        return NULL;
    }

    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, count);
    FILE *file = _wfopen(wide, write ? L"w+b" : L"rb");
    self->allocator.free(self->allocator.context, wide);

    return file;
#else
    (void)self;
    return fopen(path, write ? "w+b" : "rb");
#endif // _WIN32
}

static uint32_t read_u32(const unsigned char *data)
{
    return (uint32_t)data[0] | (uint32_t)data[1] << 8 | (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;
}

static unsigned read_u16(const unsigned char *data)
{
    return (unsigned)data[0] | (unsigned)data[1] << 8;
}

static void put_le(unsigned char *data, uint64_t value, int bytes)
{
    for (int i = 0; i < bytes; i++)
    {
        data[i] = (unsigned char)(value >> (i * 8));
    }
}

static int mask_channels(uint32_t mask)
{
    int count = 0;
    while (mask)
    {
        count += (int)(mask & 1);
        mask >>= 1;
    }

    return count;
}

int asig_wav_file_format_is_valid(const asig_soundfile_info *info)
{
    if (!info || ((info->format & ASIG_FORMAT_TYPEMASK) != ASIG_FORMAT_WAV &&
                  (info->format & ASIG_FORMAT_TYPEMASK) != ASIG_FORMAT_WAVEX) ||
        info->sample_rate <= 0 || info->channels <= 0 || info->channels > 65535 ||
        (info->format & ~(uint32_t)(ASIG_FORMAT_TYPEMASK | ASIG_FORMAT_SUBMASK)))
    {
        return 0;
    }

    if (info->channel_mask && mask_channels(info->channel_mask) != info->channels)
    {
        return 0;
    }

    unsigned subtype = info->format & ASIG_FORMAT_SUBMASK;
    int bytes = subtype == ASIG_FORMAT_PCM_U8 ? 1 : subtype == ASIG_FORMAT_PCM_16 ? 2 :
                subtype == ASIG_FORMAT_PCM_24 ? 3 : subtype == ASIG_FORMAT_PCM_32 ||
                subtype == ASIG_FORMAT_FLOAT ? 4 : subtype == ASIG_FORMAT_DOUBLE ? 8 : 0;

    return bytes && (uint64_t)info->channels * (unsigned)bytes <= 65535 &&
           (uint64_t)info->sample_rate * (unsigned)info->channels * (unsigned)bytes <= UINT32_MAX;
}

/* Emit a complete header; caller restores the audio position after patching. */
static int write_header(asig_soundfile *self)
{
    asig_wav_file *state = self->handle;
    unsigned char header[104] = {0};
    int extensible = self->info.channels > 2 || self->info.channel_mask != 0 ||
                     (self->info.format & ASIG_FORMAT_TYPEMASK) == ASIG_FORMAT_WAVEX;
    unsigned fmt_size = extensible ? 40 : state->floating ? 18 : 16;
    unsigned data_start = 12 + 8 + fmt_size + (state->floating ? 12 : 0) + 8;
    uint64_t data_size = (uint64_t)self->info.frames * (unsigned)self->info.channels * (unsigned)state->bytes;
    uint64_t riff_size = data_start - 8 + data_size + (data_size & 1);
    if (riff_size > UINT32_MAX || !seek_bytes(state->file, 0))
    {
        return 0;
    }

    memcpy(header, "RIFF", 4);
    put_le(header + 4, riff_size, 4);
    memcpy(header + 8, "WAVEfmt ", 8);
    put_le(header + 16, fmt_size, 4);
    put_le(header + 20, extensible ? 0xfffe : state->floating ? 3 : 1, 2);
    put_le(header + 22, (unsigned)self->info.channels, 2);
    put_le(header + 24, (unsigned)self->info.sample_rate, 4);
    put_le(header + 28, (uint64_t)self->info.sample_rate * (unsigned)self->info.channels * (unsigned)state->bytes, 4);
    put_le(header + 32, (unsigned)self->info.channels * (unsigned)state->bytes, 2);
    put_le(header + 34, (unsigned)state->bits, 2);
    if (extensible)
    {
        put_le(header + 36, 22, 2);
        put_le(header + 38, (unsigned)state->bits, 2);
        put_le(header + 40, self->info.channel_mask, 4);
        put_le(header + 44, state->floating ? 3 : 1, 4);
        /* PCM/IEEE-float subtype GUID suffix, stored as WAVE requires. */
        const unsigned char suffix[12] = {0, 0, 0x10, 0, 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71};
        memcpy(header + 48, suffix, sizeof(suffix));
    }

    unsigned offset = 20 + fmt_size;
    if (state->floating)
    {
        memcpy(header + offset, "fact", 4);
        put_le(header + offset + 4, 4, 4);
        put_le(header + offset + 8, (uint64_t)self->info.frames, 4);
        offset += 12;
    }

    memcpy(header + offset, "data", 4);
    put_le(header + offset + 4, data_size, 4);
    state->data_start = data_start;
    state->data_bytes = data_size;

    return fwrite(header, 1, data_start, state->file) == data_start;
}

static asig_status parse_header(asig_soundfile *self)
{
    asig_wav_file *state = self->handle;
    FILE *file = state->file;
    unsigned char header[40];
    if (fread(header, 1, 12, file) != 12)
    {
        return ASIG_MALFORMED_FILE;
    }

    if (memcmp(header, "RIFF", 4) || memcmp(header + 8, "WAVE", 4))
    {
        return ASIG_UNSUPPORTED_FORMAT;
    }

    uint64_t end = (uint64_t)read_u32(header + 4) + 8;
#ifdef _WIN32
    if (_fseeki64(file, 0, SEEK_END))
#else
    if (fseeko(file, 0, SEEK_END))
#endif // _WIN32
    {
        return ASIG_IO_ERROR;
    }

    int64_t file_size = tell_bytes(file);
    if (end < 12 || file_size < 0 || end > (uint64_t)file_size)
    {
        return ASIG_MALFORMED_FILE;
    }

    int have_fmt = 0, have_data = 0;
    for (uint64_t offset = 12; offset < end;)
    {
        if (end - offset < 8 || !seek_bytes(file, offset) || fread(header, 1, 8, file) != 8)
        {
            return ASIG_MALFORMED_FILE;
        }

        uint32_t size = read_u32(header + 4);
        uint64_t start = offset + 8;
        if (size > end - start || (uint64_t)size + (size & 1) > end - start)
        {
            return ASIG_MALFORMED_FILE;
        }

        if (memcmp(header, "fmt ", 4) == 0)
        {
            if (have_fmt || size < 16 || fread(header, 1, size < 40 ? size : 40, file) != (size < 40 ? size : 40))
            {
                return ASIG_MALFORMED_FILE;
            }

            unsigned tag = read_u16(header), channels = read_u16(header + 2);
            uint32_t rate = read_u32(header + 4), byte_rate = read_u32(header + 8);
            unsigned align = read_u16(header + 12), bits = read_u16(header + 14);
            int extensible = tag == 0xfffe;
            if (extensible)
            {
                const unsigned char suffix[12] = {0, 0, 0x10, 0, 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71};
                if (size < 40 || read_u16(header + 16) < 22 || read_u16(header + 18) == 0 ||
                    read_u16(header + 18) > bits ||
                    memcmp(header + 28, suffix, 12))
                {
                    return ASIG_UNSUPPORTED_FORMAT;
                }

                self->info.channel_mask = read_u32(header + 20);
                tag = read_u32(header + 24);
            }

            if ((tag != 1 && tag != 3) || (tag == 1 && bits != 8 && bits != 16 && bits != 24 && bits != 32) ||
                (tag == 3 && bits != 32 && bits != 64))
            {
                return ASIG_UNSUPPORTED_FORMAT;
            }

            if (!channels || !rate || rate > INT32_MAX || align != channels * (bits / 8) ||
                (uint64_t)rate * align != byte_rate)
            {
                return ASIG_MALFORMED_FILE;
            }

            if ((self->info.channel_mask && mask_channels(self->info.channel_mask) != (int)channels) ||
                (extensible && tag == 3 && read_u16(header + 18) != bits))
            {
                return ASIG_MALFORMED_FILE;
            }

            state->bits = (int)bits;
            state->bytes = (int)bits / 8;
            state->floating = tag == 3;
            self->info.channels = (int)channels;
            self->info.sample_rate = (int)rate;
            uint32_t encoding = tag == 3 ? (bits == 32 ? ASIG_FORMAT_FLOAT : ASIG_FORMAT_DOUBLE) :
                                bits == 8 ? ASIG_FORMAT_PCM_U8 : bits == 16 ? ASIG_FORMAT_PCM_16 :
                                bits == 24 ? ASIG_FORMAT_PCM_24 : ASIG_FORMAT_PCM_32;
            self->info.format = (extensible ? ASIG_FORMAT_WAVEX : ASIG_FORMAT_WAV) | encoding;
            have_fmt = 1;
        }
        else if (memcmp(header, "data", 4) == 0)
        {
            if (have_data)
            {
                return ASIG_UNSUPPORTED_FORMAT;
            }

            state->data_start = start;
            state->data_bytes = size;
            have_data = 1;
        }
        else if (memcmp(header, "cue ", 4) == 0)
        {
            if (size < 4 || fread(header, 1, 4, file) != 4)
            {
                return ASIG_MALFORMED_FILE;
            }

            state->cue_count = read_u32(header);
            if ((uint64_t)state->cue_count * 24 > size - 4)
            {
                return ASIG_MALFORMED_FILE;
            }

            state->cue_start = start + 4;
        }

        offset = start + size + (size & 1);
    }

    uint64_t align = (uint64_t)(unsigned)self->info.channels * (unsigned)state->bytes;
    if (!have_fmt || !have_data || !align || state->data_bytes % align)
    {
        return ASIG_MALFORMED_FILE;
    }

    self->info.frames = (int64_t)(state->data_bytes / align);
    self->info.seekable = 1;

    return seek_bytes(file, state->data_start) ? ASIG_OK : ASIG_IO_ERROR;
}

static asig_status wav_close(asig_soundfile *self)
{
    asig_wav_file *state = self->handle;
    int ok = !state->failed;
    if (state->mode == ASIG_SOUNDFILE_WRITE)
    {
        uint64_t bytes = (uint64_t)self->info.frames * (unsigned)self->info.channels * (unsigned)state->bytes;
        if (bytes & 1)
        {
            ok = (seek_bytes(state->file, state->data_start + bytes) && fputc(0, state->file) != EOF) && ok;
        }

        ok = write_header(self) && ok;
        ok = fflush(state->file) == 0 && ok;
    }

    ok = fclose(state->file) == 0 && ok;
    self->allocator.free(self->allocator.context, state);

    return ok ? ASIG_OK : ASIG_IO_ERROR;
}

static asig_status wav_seek(asig_soundfile *self, int64_t offset, int origin, int64_t *position)
{
    asig_wav_file *state = self->handle;
    int64_t base = origin == SEEK_SET ? 0 : origin == SEEK_CUR ? state->position : self->info.frames;
    if ((origin != SEEK_SET && origin != SEEK_CUR && origin != SEEK_END) ||
        (offset > 0 && base > INT64_MAX - offset) || (offset < 0 && base < INT64_MIN - offset))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    int64_t target = base + offset;
    if (target < 0 || target > self->info.frames)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    uint64_t bytes = (uint64_t)target * (unsigned)self->info.channels * (unsigned)state->bytes;
    if (!seek_bytes(state->file, state->data_start + bytes))
    {
        return ASIG_IO_ERROR;
    }

    state->position = target;
    if (position)
    {
        *position = target;
    }

    return ASIG_OK;
}

static asig_status wav_transfer(asig_soundfile *self, void *data, size_t frames, size_t *actual, int write, int wide)
{
    asig_wav_file *state = self->handle;
    if ((write && state->mode != ASIG_SOUNDFILE_WRITE) || (!write && state->mode != ASIG_SOUNDFILE_READ))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (!write && frames > (uint64_t)(self->info.frames - state->position))
    {
        frames = (size_t)(self->info.frames - state->position);
    }

    uint64_t align = (unsigned)self->info.channels * (uint64_t)(unsigned)state->bytes;
    if (write && ((uint64_t)state->position + frames > (UINT32_MAX - state->data_start - 1) / align))
    {
        return ASIG_UNSUPPORTED_FORMAT;
    }

    unsigned char bytes[8];
    for (size_t frame = 0; frame < frames; frame++)
    {
        for (int channel = 0; channel < self->info.channels; channel++)
        {
            size_t index = frame * (size_t)self->info.channels + (size_t)channel;
            double value;
            if (write)
            {
                value = wide ? ((const double *)data)[index] : ((const float *)data)[index];
                if (state->floating)
                {
                    if (state->bits == 32)
                    {
                        float sample = (float)value;
                        uint32_t bits;
                        memcpy(&bits, &sample, 4);
                        put_le(bytes, bits, 4);
                    }
                    else
                    {
                        uint64_t bits;
                        memcpy(&bits, &value, 8);
                        put_le(bytes, bits, 8);
                    }
                }
                else
                {
                    if (!isfinite(value))
                    {
                        value = 0;
                    }

                    double scale = ldexp(1.0, state->bits - 1);
                    double scaled = value * scale;
                    int64_t integer = scaled >= scale - 1 ? (int64_t)(scale - 1) :
                                      scaled <= -scale ? -(int64_t)scale : (int64_t)llrint(scaled);
                    if (state->bits == 8)
                    {
                        integer += 128;
                    }

                    put_le(bytes, (uint64_t)integer, state->bytes);
                }

                if (fwrite(bytes, 1, (size_t)state->bytes, state->file) != (size_t)state->bytes)
                {
                    state->failed = 1;
                    return ASIG_IO_ERROR;
                }
            }
            else
            {
                if (fread(bytes, 1, (size_t)state->bytes, state->file) != (size_t)state->bytes)
                {
                    return ASIG_MALFORMED_FILE;
                }

                if (state->floating)
                {
                    if (state->bits == 32)
                    {
                        uint32_t bits = read_u32(bytes);
                        float sample;
                        memcpy(&sample, &bits, 4);
                        value = sample;
                    }
                    else
                    {
                        uint64_t bits = (uint64_t)read_u32(bytes) | (uint64_t)read_u32(bytes + 4) << 32;
                        memcpy(&value, &bits, 8);
                    }
                }
                else if (state->bits == 8)
                {
                    value = ((int)bytes[0] - 128) / 128.0;
                }
                else
                {
                    uint32_t bits = 0;
                    for (int i = 0; i < state->bytes; i++)
                    {
                        bits |= (uint32_t)bytes[i] << (8 * i);
                    }

                    int64_t integer = bits;
                    if (bits & (UINT32_C(1) << (state->bits - 1)))
                    {
                        integer -= INT64_C(1) << state->bits;
                    }

                    value = (double)integer / ldexp(1.0, state->bits - 1);
                }

                if (wide)
                {
                    ((double *)data)[index] = value;
                }
                else
                {
                    ((float *)data)[index] = (float)value;
                }
            }
        }

        state->position++;
        (*actual)++;
        if (write && state->position > self->info.frames)
        {
            self->info.frames = state->position;
        }
    }

    return ASIG_OK;
}

static asig_status wav_cues(asig_soundfile *self, uint64_t *offsets, size_t capacity, size_t *count)
{
    asig_wav_file *state = self->handle;
    *count = state->cue_count;
    if (!offsets)
    {
        return ASIG_OK;
    }

    if (capacity < *count)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    int64_t saved = tell_bytes(state->file);
    asig_status status = ASIG_OK;
    for (size_t i = 0; i < *count; i++)
    {
        unsigned char cue[24];
        if (!seek_bytes(state->file, state->cue_start + i * 24) || fread(cue, 1, 24, state->file) != 24)
        {
            status = ASIG_IO_ERROR;
            break;
        }

        offsets[i] = read_u32(cue + 20);
        if (offsets[i] > (uint64_t)self->info.frames)
        {
            status = ASIG_MALFORMED_FILE;
            break;
        }
    }

    if (saved < 0 || !seek_bytes(state->file, (uint64_t)saved))
    {
        status = ASIG_IO_ERROR;
    }

    return status;
}

static asig_status wav_quality(asig_soundfile *self, double quality)
{
    (void)self;
    (void)quality;

    return ASIG_OK;
}

/* Complete private dispatch for the built-in file object. */
static const asig_soundfile_ops wav_ops = {wav_close, wav_seek, wav_transfer, wav_cues, wav_quality};

asig_status asig_wav_file_open(asig_soundfile *self, const char *path, int mode)
{
    asig_wav_file *state = self->allocator.alloc(self->allocator.context, sizeof(*state));
    if (!state)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memset(state, 0, sizeof(*state));
    state->mode = mode;
    self->status = ASIG_IO_ERROR;
    state->file = open_path(self, path, mode == ASIG_SOUNDFILE_WRITE);
    if (!state->file)
    {
        self->allocator.free(self->allocator.context, state);
        return self->status;
    }

    self->handle = state;
    self->ops = &wav_ops;
    asig_status status;
    if (mode == ASIG_SOUNDFILE_READ)
    {
        status = parse_header(self);
    }
    else
    {
        unsigned subtype = self->info.format & ASIG_FORMAT_SUBMASK;
        state->floating = subtype == ASIG_FORMAT_FLOAT || subtype == ASIG_FORMAT_DOUBLE;
        state->bits = subtype == ASIG_FORMAT_PCM_U8 ? 8 : subtype == ASIG_FORMAT_PCM_16 ? 16 :
                      subtype == ASIG_FORMAT_PCM_24 ? 24 : subtype == ASIG_FORMAT_DOUBLE ? 64 : 32;
        state->bytes = state->bits / 8;
        self->info.frames = 0;
        self->info.seekable = 1;
        status = write_header(self) ? ASIG_OK : ASIG_IO_ERROR;
    }

    if (status == ASIG_OK)
    {
        status = asig_soundfile_init_transfer_limits(self);
    }

    if (status != ASIG_OK)
    {
        fclose(state->file);
        self->allocator.free(self->allocator.context, state);
        self->handle = NULL;
        self->ops = NULL;
    }

    return status;
}

asig_status asig_wav_file_get_format(int index, int encoding, uint32_t *format, const char **name)
{
    /* Supported portable uncompressed encodings, independent of sample precision. */
    static const uint32_t formats[] = {ASIG_FORMAT_PCM_U8, ASIG_FORMAT_PCM_16, ASIG_FORMAT_PCM_24,
                                      ASIG_FORMAT_PCM_32, ASIG_FORMAT_FLOAT, ASIG_FORMAT_DOUBLE};
    static const char *names[] = {"Unsigned PCM 8", "PCM 16", "PCM 24", "PCM 32", "IEEE float 32", "IEEE float 64"};
    if (index < 0 || index >= (encoding ? 6 : 2))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (format)
    {
        *format = encoding ? formats[index] : index == 0 ? ASIG_FORMAT_WAV : ASIG_FORMAT_WAVEX;
    }

    if (name)
    {
        *name = encoding ? names[index] : index == 0 ? "WAV" : "WAV (extensible)";
    }

    return ASIG_OK;
}
