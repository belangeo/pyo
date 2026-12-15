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

#include "pattern.h"

#include <math.h>
#include <string.h>

static void process_scalar(asig_pattern *self)
{
    asig_sample time = self->time;
    if (self->initial)
    {
        self->initial = 0;
        self->current_time = time;
    }

    for (int i = 0; i < self->base.bufsize && !self->destroy_pending; i++)
    {
        if (self->current_time >= time && self->callback)
        {
            self->current_time = 0;
            self->callback(self->object, i);
        }

        self->current_time += self->sample_to_sec;
    }
}

static void process_audio(asig_pattern *self)
{
    const asig_sample *time = self->time_source->data;
    if (self->initial)
    {
        self->initial = 0;
        self->current_time = isfinite(time[0]) ? time[0] : 0;
    }

    for (int i = 0; i < self->base.bufsize && !self->destroy_pending; i++)
    {
        if (isfinite(time[i]) && self->current_time >= time[i] && self->callback)
        {
            self->current_time = 0;
            self->callback(self->object, i);
        }

        self->current_time += self->sample_to_sec;
    }
}

static void process_callback(void *object)
{
    asig_pattern_process(object);
}

asig_status asig_pattern_init(
    asig_pattern *self,
    double sample_rate,
    int frames,
    double time,
    asig_pattern_callback callback,
    void *object,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!isfinite(time) || !isfinite((asig_sample)time) || !asig_sample_rate_is_valid(sample_rate) ||
        !isfinite((asig_sample)(1.0/sample_rate)) || (asig_sample)(1.0/sample_rate) <= 0)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->callback = callback;
    self->object = object;
    self->time = time;
    self->sample_to_sec = 1.0/sample_rate;
    self->initial = 1;
    self->process = process_scalar;

    return ASIG_OK;
}

asig_status asig_pattern_init_from_server(
    asig_pattern *self,
    const asig_server *server,
    double time,
    asig_pattern_callback callback,
    void *object,
    const asig_allocator *allocator
)
{
    return asig_pattern_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        time,
        callback,
        object,
        allocator
    );
}

asig_status asig_pattern_process(asig_pattern *self)
{
    if (!self || !self->base.data || self->processing || self->destroy_pending)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->processing = 1;
    self->process(self);
    self->processing = 0;
    if (self->destroy_pending)
    {
        asig_pattern_destroy(self);
    }

    return ASIG_OK;
}

asig_status asig_pattern_set_callback(asig_pattern *self, asig_pattern_callback callback, void *object)
{
    if (!self || !self->base.data || self->destroy_pending)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->callback = callback;
    self->object = object;

    return ASIG_OK;
}

void asig_pattern_destroy(asig_pattern *self)
{
    if (!self)
    {
        return;
    }

    if (self->processing)
    {
        self->destroy_pending = 1;
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_pattern_set_time(asig_pattern *self, double time, const asig_stream *source)
{
    if (!self || !self->base.data || self->destroy_pending || !isfinite(time) || !isfinite((asig_sample)time) ||
        (source && !asig_stream_is_valid(source, self->base.bufsize))) { return ASIG_INVALID_ARGUMENT; }
    self->time = time;
    self->time_source = source;
    self->process = source ? process_audio : process_scalar;

    return ASIG_OK;
}

asig_status asig_pattern_reset(asig_pattern *self)
{
    if (!self || !self->base.data || self->destroy_pending)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->initial = 1;

    return ASIG_OK;
}
