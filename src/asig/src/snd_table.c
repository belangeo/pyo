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

#include "snd_table.h"
#include "soundfile.h"
#include "table_internal.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Decode bounded frame chunks into a temporary mono owner before committing changes. */
static asig_status read_region(
    asig_snd_table *self,
    const char *path,
    int channel,
    asig_sample start,
    asig_sample stop,
    asig_data_table *result
)
{
    if (!self || !self->storage.table.data || !path || !isfinite(start) || !isfinite(stop))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_soundfile file;
    asig_soundfile_info info = {0};
    asig_status status = asig_soundfile_open(&file, path, ASIG_SOUNDFILE_READ, &info, &self->storage.allocator);
    if (status != ASIG_OK)
    {
        return status;
    }

    if (info.frames <= 0 || (uint64_t)info.frames > (uint64_t)PTRDIFF_MAX ||
        info.channels <= 0 || channel < 0 || channel >= info.channels)
    {
        asig_soundfile_close(&file);

        return ASIG_INVALID_ARGUMENT;
    }

    double begin_time = start * info.sample_rate;
    double end_time = stop * info.sample_rate;
    size_t begin = start < 0 || begin_time > (double)info.frames ? 0 : (size_t)begin_time;
    size_t end = stop <= 0 || stop <= start || end_time > (double)info.frames ?
        (size_t)info.frames : (size_t)end_time;
    if (channel < 0 || channel >= info.channels || end <= begin ||
        info.frames < 0 || (uint64_t)info.frames > SIZE_MAX ||
        (size_t)info.channels > SIZE_MAX / (4096 * sizeof(asig_sample)))
    {
        asig_soundfile_close(&file);

        return ASIG_INVALID_ARGUMENT;
    }

    status = asig_data_table_init(result, end - begin, info.sample_rate, &self->storage.allocator);
    asig_sample *buffer = NULL;
    if (status == ASIG_OK)
    {
        buffer = self->storage.allocator.alloc(
            self->storage.allocator.context,
            4096 * (size_t)info.channels * sizeof(*buffer)
        );
        if (!buffer)
        {
            status = ASIG_OUT_OF_MEMORY;
        }
    }

    int64_t actual_position;
    if (status == ASIG_OK)
    {
        status = asig_soundfile_seek(&file, (int64_t)begin, SEEK_SET, &actual_position);
    }

    size_t offset = 0;
    while (status == ASIG_OK && offset < end - begin)
    {
        size_t frames = end - begin - offset;
        if (frames > 4096)
        {
            frames = 4096;
        }

        size_t actual = 0;
#ifdef ASIG_USE_DOUBLE
        status = asig_soundfile_read_double(&file, buffer, frames, &actual);
#else
        status = asig_soundfile_read_float(&file, buffer, frames, &actual);
#endif // ASIG_USE_DOUBLE
        if (status == ASIG_OK && actual != frames)
        {
            status = ASIG_MALFORMED_FILE;
        }

        if (status == ASIG_OK)
        {
            for (size_t i = 0; i < frames; i++)
            {
                result->table.data[offset + i] = buffer[i * (size_t)info.channels + (size_t)channel];
            }

            offset += frames;
        }
    }

    self->storage.allocator.free(self->storage.allocator.context, buffer);
    asig_status closed = asig_soundfile_close(&file);
    if (status == ASIG_OK)
    {
        status = closed;
    }

    if (status == ASIG_OK)
    {
        result->table.data[result->table.size] = result->table.data[0];
    }
    else
    {
        asig_data_table_destroy(result);
    }

    return status;
}

asig_status asig_snd_table_init(asig_snd_table *self, double sampling_rate, const asig_allocator *allocator)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    asig_sample rate = (asig_sample)sampling_rate;
    if (!isfinite(rate) || rate < 1 || (double)rate > INT_MAX)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->host_rate = rate;

    return asig_data_table_init(&self->storage, (size_t)rate, (int)rate, &selected);
}

void asig_snd_table_destroy(asig_snd_table *self)
{
    if (self)
    {
        asig_data_table_destroy(&self->storage);
    }
}

/* Retain the stable descriptor address and recording state while replacing owned samples. */
static void commit_table(asig_snd_table *self, asig_data_table *replacement)
{
    size_t pointer = self->storage.table.pointer;
    asig_sample feedback = self->storage.table.feedback;
    asig_data_table_destroy(&self->storage);
    self->storage = *replacement;
    self->storage.table.pointer = pointer;
    self->storage.table.feedback = feedback;
}

asig_status asig_snd_table_load(
    asig_snd_table *self,
    const char *path,
    int channel,
    asig_sample start,
    asig_sample stop
)
{
    asig_data_table replacement = {0};
    asig_status status = read_region(self, path, channel, start, stop, &replacement);
    if (status == ASIG_OK)
    {
        commit_table(self, &replacement);
    }

    return status;
}

asig_status asig_snd_table_insert(
    asig_snd_table *self,
    const char *path,
    int channel,
    asig_sample start,
    asig_sample stop,
    asig_sample crossfade,
    asig_sample position
)
{
    if (!self || !self->storage.table.data || !isfinite(crossfade) || crossfade < 0 || !isfinite(position))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_data_table source = {0}, replacement = {0};
    asig_status status = read_region(self, path, channel, start, stop, &source);
    if (status != ASIG_OK)
    {
        return status;
    }

    size_t old_size = self->storage.table.size, added = source.table.size;
    double fade_count = crossfade * self->host_rate;
    double insert_count = position * self->host_rate;
    if (!isfinite(fade_count) || !isfinite(insert_count) || fade_count >= (double)PTRDIFF_MAX)
    {
        asig_data_table_destroy(&source);

        return ASIG_INVALID_ARGUMENT;
    }

    size_t fade = (size_t)fade_count;
    int prepend = position <= 0;
    int append = !prepend && position >= (asig_sample)((old_size - 1) / (size_t)self->storage.table.sampling_rate);
    size_t insertion = prepend ? 0 : append ? old_size : (size_t)insert_count;
    if (insertion >= old_size && !append)
    {
        insertion = old_size - 1;
    }

    if (prepend || append)
    {
        if (fade >= added)
        {
            fade = added - 1;
        }

        if (fade >= old_size)
        {
            fade = old_size - 1;
        }
    }
    else
    {
        ptrdiff_t bounded = (ptrdiff_t)fade;
        if (bounded >= (ptrdiff_t)(added / 2))
        {
            bounded = (ptrdiff_t)(added / 2) - 5;
        }

        if (bounded >= (ptrdiff_t)insertion)
        {
            bounded = (ptrdiff_t)insertion - 5;
        }

        if (bounded >= (ptrdiff_t)(old_size - insertion))
        {
            bounded = (ptrdiff_t)(old_size - insertion) - 5;
        }

        fade = bounded < 0 ? 0 : (size_t)bounded;
    }

    size_t overlap = prepend || append ? fade : 2 * fade;
    if (added > SIZE_MAX - old_size || !asig_table_size_is_valid(old_size + added - overlap))
    {
        asig_data_table_destroy(&source);

        return ASIG_INVALID_ARGUMENT;
    }

    size_t size = old_size + added - overlap;
    status = asig_data_table_init(&replacement, size, source.table.sampling_rate, &self->storage.allocator);
    if (status != ASIG_OK)
    {
        asig_data_table_destroy(&source);

        return status;
    }

    asig_sample *dest = replacement.table.data;
    const asig_sample *old = self->storage.table.data, *input = source.table.data;
    if (append)
    {
        size_t boundary = old_size - fade;
        memcpy(dest, old, boundary * sizeof(*dest));
        for (size_t i = 0; i < added; i++)
        {
            if (fade && i < fade)
            {
                asig_sample gain = ASIG_SQRT(i / (asig_sample)fade);
                dest[boundary + i] = input[i] * gain + old[boundary + i] * (1. - gain);
            }
            else
            {
                dest[boundary + i] = input[i];
            }
        }
    }
    else if (prepend)
    {
        size_t boundary = added - fade;
        for (size_t i = 0; i < added; i++)
        {
            if (fade && i >= boundary)
            {
                asig_sample gain = ASIG_SQRT((i - boundary) / (asig_sample)fade);
                dest[i] = input[i] * (1. - gain) + old[i - boundary] * gain;
            }
            else
            {
                dest[i] = input[i];
            }
        }

        memcpy(dest + added, old + fade, (old_size - fade) * sizeof(*dest));
    }
    else
    {
        size_t boundary = insertion - fade;
        memcpy(dest, old, boundary * sizeof(*dest));
        for (size_t i = 0; i < added; i++)
        {
            if (fade && i <= fade)
            {
                asig_sample gain = ASIG_SQRT(i / (asig_sample)fade);
                dest[boundary + i] = input[i] * gain + old[boundary + i] * (1.0 - gain);
            }
            else if (fade && i >= added - fade)
            {
                asig_sample gain = ASIG_SQRT((added - i) / (asig_sample)fade);
                size_t read = fade - (added - i) + insertion;
                dest[boundary + i] = input[i] * gain + old[read] * (1.0 - gain);
            }
            else
            {
                dest[boundary + i] = input[i];
            }
        }

        memcpy(dest + boundary + added, old + insertion + fade,
            (old_size - insertion - fade) * sizeof(*dest));
    }

    dest[size] = dest[0];
    commit_table(self, &replacement);
    asig_data_table_destroy(&source);

    return ASIG_OK;
}

asig_status asig_snd_table_envelope(const asig_snd_table *self, asig_sample *output, size_t count)
{
    if (!self || !self->storage.table.data || !output || !count || count > self->storage.table.size)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    size_t step = self->storage.table.size / count, index = 0;
    for (size_t i = 0; i < count; i++)
    {
        asig_sample amplitude = 0;
        for (size_t j = 0; j < step; j++)
        {
            if (ASIG_FABS(self->storage.table.data[index++]) > amplitude)
            {
                amplitude = self->storage.table.data[index];
            }
        }

        output[i] = amplitude * .5;
    }

    return ASIG_OK;
}
