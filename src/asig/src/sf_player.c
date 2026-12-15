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

#include "sf_player.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Fixed-size disk read windows keep workspace independent of playback speed. */
#define SF_CACHE_FRAMES 256
/* Largest representable sample used before narrowing controls. */
#ifdef ASIG_USE_DOUBLE
#define SF_SAMPLE_MAX DBL_MAX
#else
#define SF_SAMPLE_MAX FLT_MAX
#endif // ASIG_USE_DOUBLE

static void sf_player_callback(void *object)
{
    asig_sf_player_process(object);
}

static void sf_player_expire(void *object)
{
    asig_sf_player_stop(object);
}

static int usable_file(const asig_soundfile *file, double sample_rate)
{
    return file->info.seekable && file->info.frames > 0 && file->info.frames < INT64_C(9007199254740992) &&
           file->info.channels > 0 && file->info.sample_rate > 0 &&
           isfinite(file->info.sample_rate / sample_rate) && file->info.sample_rate / sample_rate <= SF_SAMPLE_MAX;
}

asig_status asig_sf_player_init(
    asig_sf_player *self,
    double sample_rate,
    int frames,
    const char *path,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_allocator_is_valid(&selected) || !asig_sample_rate_is_valid(sample_rate) || frames <= 0)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_soundfile_info info = {0};
    asig_status status = asig_soundfile_open(&self->file, path, ASIG_SOUNDFILE_READ, &info, &selected);
    if (status != ASIG_OK)
    {
        return status;
    }

    if (!usable_file(&self->file, sample_rate) ||
        (size_t)info.channels > SIZE_MAX / SF_CACHE_FRAMES / sizeof(asig_sample))
    {
        asig_soundfile_close(&self->file);
        return ASIG_INVALID_ARGUMENT;
    }

    status = asig_multi_output_init(
        &self->base,
        sample_rate,
        frames,
        (size_t)info.channels,
        &selected,
        sf_player_callback,
        self
    );
    if (status != ASIG_OK)
    {
        asig_soundfile_close(&self->file);
        return status;
    }

    self->triggers = selected.alloc(selected.context, (size_t)frames * sizeof(asig_sample));
    self->cache = selected.alloc(selected.context, (size_t)info.channels * SF_CACHE_FRAMES * sizeof(asig_sample));
    if (!self->triggers || !self->cache)
    {
        asig_sf_player_destroy(self);
        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->triggers, 0, (size_t)frames * sizeof(asig_sample));
    asig_stream_init(&self->completion, frames, self->triggers, NULL, NULL);

    self->base.stream.on_duration = sf_player_expire;
    self->speed = 1;
    self->sr_scale = (asig_sample)(info.sample_rate / sample_rate);
    self->cache_start = -1;
    self->init = 1;

    asig_sf_player_set_interp(self, 2);

    return ASIG_OK;
}

asig_status asig_sf_player_init_from_server(
    asig_sf_player *self,
    const asig_server *server,
    const char *path,
    const asig_allocator *allocator
)
{
    return asig_sf_player_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        path,
        allocator
    );
}

void asig_sf_player_destroy(asig_sf_player *self)
{
    if (!self)
    {
        return;
    }

    asig_soundfile_close(&self->file);

    if (self->triggers)
    {
        self->base.allocator.free(self->base.allocator.context, self->triggers);
    }

    if (self->cache)
    {
        self->base.allocator.free(self->base.allocator.context, self->cache);
    }

    asig_multi_output_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_sf_player_set_sound(asig_sf_player *self, const char *path)
{
    if (!self || !self->base.outputs)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_soundfile next = {0};
    asig_soundfile_info info = {0};
    asig_status status = asig_soundfile_open(&next, path, ASIG_SOUNDFILE_READ, &info, &self->base.allocator);
    if (status != ASIG_OK)
    {
        return status;
    }

    if (!usable_file(&next, self->base.sr) || (size_t)info.channels != self->base.output_count)
    {
        asig_soundfile_close(&next);
        return ASIG_INVALID_ARGUMENT;
    }

    asig_soundfile_close(&self->file);

    self->file = next;
    self->sr_scale = (asig_sample)(info.sample_rate / self->base.sr);
    self->start_pos = 0;
    self->pointer_pos = 0;
    self->cache_start = -1;
    self->cache_frames = 0;

    return ASIG_OK;
}

asig_status asig_sf_player_set_speed(asig_sf_player *self, double value)
{
    if (!self || !isfinite(value))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->speed = value;
    self->speed_stream = NULL;

    return ASIG_OK;
}

asig_status asig_sf_player_set_speed_stream(asig_sf_player *self, const asig_stream *source)
{
    if (!self || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->speed_stream = source;

    return ASIG_OK;
}

asig_status asig_sf_player_set_offset(asig_sf_player *self, double seconds)
{
    if (!self || !isfinite(seconds))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    double position = seconds * self->base.sr * self->sr_scale;
    self->start_pos = isfinite(position) && fabs(position) <= SF_SAMPLE_MAX ? (asig_sample)position : 0;
    if (self->start_pos < 0 || self->start_pos >= self->file.info.frames)
    {
        self->start_pos = 0;
    }

    return ASIG_OK;
}

asig_status asig_sf_player_set_interp(asig_sf_player *self, int mode)
{
    asig_interpolation_fn interpolate = asig_interpolation_select(mode);
    if (!self || !interpolate)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->interp = mode == 0 ? 2 : mode;
    self->interpolate = interpolate;

    return ASIG_OK;
}

void asig_sf_player_set_loop(asig_sf_player *self, int enabled)
{
    self->loop = enabled;
}

void asig_sf_player_reset(asig_sf_player *self)
{
    self->init = 1;
    self->pointer_pos = self->start_pos;
}

void asig_sf_player_play(asig_sf_player *self)
{
    asig_sf_player_reset(self);
    asig_stream_start(&self->base.stream, 0, 0, 0, 0);
}

void asig_sf_player_stop(asig_sf_player *self)
{
    asig_stream_stop(&self->base.stream);
    memset(self->base.samples, 0, (size_t)self->base.bufsize * self->base.output_count * sizeof(asig_sample));
    memset(self->triggers, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
}

const asig_stream *asig_sf_player_get_completion(asig_sf_player *self)
{
    return &self->completion;
}

/* Map a logical interpolation halo frame through the configured file/loop boundaries. */
static asig_sample fetch(asig_sf_player *self, double position, int channel, int reverse)
{
    if (self->last_status != ASIG_OK)
    {
        return 0;
    }

    double length = (double)self->file.info.frames;
    if (position < 0 || position >= length)
    {
        if (!self->loop)
        {
            return 0;
        }

        double start = self->start_pos;
        if (reverse)
        {
            double period = start == 0 ? length - 1 : start;
            position = period > 0 ? fmod(position, period) : 0;
            if (position < 0)
            {
                position += period;
            }
        }
        else
        {
            double period = length - start;
            position = start + fmod(position - length, period);
            if (position < start)
            {
                position += period;
            }
        }
    }

    int64_t frame = (int64_t)position;
    if (self->cache_start < 0 || frame < self->cache_start ||
        (uint64_t)(frame - self->cache_start) >= self->cache_frames)
    {
        /* Keep a halo on both sides so reverse/cubic reads reuse the disk window. */
        int64_t start = frame > SF_CACHE_FRAMES / 2 ? frame - SF_CACHE_FRAMES / 2 : 0;
        asig_status status = asig_soundfile_seek(&self->file, start, SEEK_SET, NULL);
        size_t count = 0;

        if (status == ASIG_OK)
        {
#ifdef ASIG_USE_DOUBLE
            status = asig_soundfile_read_double(&self->file, self->cache, SF_CACHE_FRAMES, &count);
#else
            status = asig_soundfile_read_float(&self->file, self->cache, SF_CACHE_FRAMES, &count);
#endif // ASIG_USE_DOUBLE
        }

        self->cache_start = start;
        self->cache_frames = count;

        if (status != ASIG_OK || (uint64_t)(frame - start) >= count)
        {
            self->last_status = status == ASIG_OK ? ASIG_IO_ERROR : status;
            return 0;
        }
    }

    return self->cache[(size_t)(frame - self->cache_start) * self->base.output_count + (size_t)channel];
}

asig_status asig_sf_player_process(asig_sf_player *self)
{
    memset(self->triggers, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
    memset(self->base.samples, 0, (size_t)self->base.bufsize * self->base.output_count * sizeof(asig_sample));

    self->last_status = ASIG_OK;
    double control = self->speed_stream ? (double)self->speed_stream->data[0] : self->speed;

    if (!isfinite(control) || fabs(control) > SF_SAMPLE_MAX || control == 0)
    {
        return ASIG_OK;
    }

    asig_sample speed = (asig_sample)control;
    asig_sample delta = (asig_sample)fabs(speed) * self->sr_scale;
    if (!isfinite(delta) || (double)delta > SF_SAMPLE_MAX / self->base.bufsize)
    {
        return ASIG_OK;
    }

    int reverse = speed < 0;
    double length = (double)self->file.info.frames;
    double reverse_start = self->start_pos == 0 ? length - 1 : self->start_pos;
    if (reverse && self->pointer_pos == 0)
    {
        self->pointer_pos = length - 1;
    }

    if ((!reverse && self->pointer_pos >= length) || (reverse && self->pointer_pos <= 0))
    {
        if (!self->loop)
        {
            asig_sf_player_stop(self);
            return ASIG_OK;
        }

        double period = reverse ? reverse_start : (double)((asig_sample)self->file.info.frames - self->start_pos);
        if (period > 0)
        {
            /* Preserve the single-wrap operation order on its defined domain. */
            if (!reverse && self->pointer_pos < length + period)
            {
                self->pointer_pos -= period;
            }
            else if (reverse && self->pointer_pos > -period)
            {
                self->pointer_pos += period;
            }
            else
            {
                self->pointer_pos = fmod(self->pointer_pos - (reverse ? 0 : self->start_pos), period);
                if (self->pointer_pos <= 0)
                {
                    self->pointer_pos += period;
                }

                if (!reverse)
                {
                    self->pointer_pos += self->start_pos;
                }
            }
        }
    }

    double saved = self->pointer_pos;
    double index = floor(self->pointer_pos) + (reverse ? 1 : 0);
    for (int i = 0; i < self->base.bufsize; i++)
    {
        asig_sample buffer_position = (asig_sample)(reverse ? index - self->pointer_pos : self->pointer_pos - index);
        double integer = floor(buffer_position);
        asig_sample fraction = (asig_sample)((double)buffer_position - integer);
        double base = reverse ? index - 1 - integer : index + integer;
        int direction = reverse ? -1 : 1;

        for (size_t channel = 0; channel < self->base.output_count; channel++)
        {
            asig_sample samples[6] = {0};
            samples[1] = fetch(self, base, (int)channel, reverse);
            if (self->interp != 1)
            {
                samples[2] = fetch(self, base + direction, (int)channel, reverse);
            }

            if (self->interp == 4)
            {
                samples[0] = integer == 0 ? samples[1] + (samples[1] - samples[2]) :
                             fetch(self, base - direction, (int)channel, reverse);
                samples[3] = fetch(self, base + 2 * direction, (int)channel, reverse);
            }

            self->base.outputs[channel].data[i] = self->interpolate(samples, 1, fraction, 5);

            if (self->last_status != ASIG_OK)
            {
                break;
            }
        }

        if (self->last_status != ASIG_OK)
        {
            break;
        }

        self->pointer_pos += reverse ? -delta : delta;
    }

    if (self->last_status != ASIG_OK)
    {
        self->pointer_pos = saved;
        asig_sf_player_stop(self);
        return self->last_status;
    }

    if (!reverse && self->pointer_pos >= length)
    {
        self->triggers[0] = 1;
    }
    else if (reverse && self->pointer_pos <= 0)
    {
        if (self->init == 0)
        {
            self->triggers[0] = 1;
        }
        else
        {
            self->init = 0;
        }
    }

    return ASIG_OK;
}
