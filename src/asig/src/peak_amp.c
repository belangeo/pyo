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

#include "peak_amp.h"

#include <math.h>
#include <string.h>

static void process_stream(void *object)
{
    asig_peak_amp_process(object);
}

asig_status asig_peak_amp_init(
    asig_peak_amp *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    memset(self, 0, sizeof(*self));
    if (!asig_stream_is_valid(input, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, allocator, process_stream, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_peak_amp_init_from_server(
    asig_peak_amp *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_peak_amp_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_peak_amp_destroy(asig_peak_amp *self)
{
    if (self)
    {
        asig_object_destroy(&self->base);
        memset(self, 0, sizeof(*self));
    }
}

asig_status asig_peak_amp_set_input(asig_peak_amp *self, const asig_stream *input)
{
    if (!self || !asig_stream_is_valid(input, self->base.bufsize) || input->data == self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

void asig_peak_amp_process(asig_peak_amp *self)
{
    asig_sample peak = 0.0;
    for (int i = 0; i < self->base.bufsize; ++i)
    {
        asig_sample value = self->input->data[i];
        if (value < 0.0)
        {
            value = -value;
        }

        if (value > peak)
        {
            peak = value;
        }

        self->base.data[i] = self->follow;
    }

    self->follow = peak;
    self->base.postprocess(&self->base);
}

asig_stream *asig_peak_amp_get_stream(asig_peak_amp *self)
{
    return &self->base.stream;
}

asig_sample *asig_peak_amp_get_data(asig_peak_amp *self)
{
    return self->base.data;
}

asig_sample asig_peak_amp_get_value(const asig_peak_amp *self)
{
    return self->follow;
}
