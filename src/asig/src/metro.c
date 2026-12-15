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

#include "metro.h"

#include <float.h>
#include <math.h>
#include <string.h>

static void metro_callback(void *object)
{
    asig_metro_process(object);
}

asig_status asig_metro_init(
    asig_metro *self,
    double sample_rate,
    int frames,
    double offset,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!isfinite(offset) || offset < 0 || offset >= 1 ||
        !asig_sample_rate_is_valid(sample_rate) || !isfinite(1.0 / sample_rate))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, metro_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->sample_to_sec = 1.0 / sample_rate;
    self->time = 1;
    self->offset = offset;
    self->flag = 1;

    return ASIG_OK;
}

asig_status asig_metro_init_from_server(
    asig_metro *self,
    const asig_server *server,
    double offset,
    const asig_allocator *allocator
)
{
    return asig_metro_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        offset,
        allocator
    );
}

void asig_metro_destroy(asig_metro *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_metro_set_time(asig_metro *self, double value)
{
    if (!self || !isfinite(value) || value <= 0)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->time = value;
    self->time_stream = NULL;

    return ASIG_OK;
}

asig_status asig_metro_set_time_stream(asig_metro *self, const asig_stream *source)
{
    if (!self || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->time_stream = source;

    return ASIG_OK;
}

void asig_metro_process(asig_metro *self)
{
    for (int i = 0; i < self->base.bufsize; i++)
    {
        double time = self->time_stream ? (double)self->time_stream->data[i] : self->time;
        double offset = time * self->offset;
        asig_sample value = 0;

        if (isfinite(time) && time > 0)
        {
            if (self->current_time >= time)
            {
                self->current_time -= time;
                self->flag = 1;
            }
            else if (self->current_time >= offset && self->flag == 1)
            {
                value = 1;
                self->flag = 0;
            }
        }

        self->base.data[i] = value;
        double next_time = self->current_time + self->sample_to_sec;
        self->current_time = isfinite(next_time) ? next_time : DBL_MAX;
    }

    self->base.postprocess(&self->base);
}

void asig_metro_play(asig_metro *self)
{
    asig_object_play(&self->base);
}

void asig_metro_stop(asig_metro *self)
{
    asig_object_stop(&self->base);
}

asig_stream *asig_metro_get_stream(asig_metro *self)
{
    return &self->base.stream;
}
