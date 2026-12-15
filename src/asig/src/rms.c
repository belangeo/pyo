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

#include "rms.h"

#include <math.h>
#include <string.h>

static void process_stream(void *object)
{
    asig_rms_process(object);
}

asig_status asig_rms_init(
    asig_rms *self,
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

asig_status asig_rms_init_from_server(
    asig_rms *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_rms_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_rms_destroy(asig_rms *self)
{
    if (self)
    {
        asig_object_destroy(&self->base);
        memset(self, 0, sizeof(*self));
    }
}

asig_status asig_rms_set_input(asig_rms *self, const asig_stream *input)
{
    if (!self || !asig_stream_is_valid(input, self->base.bufsize) || input->data == self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

void asig_rms_process(asig_rms *self)
{
    asig_sample sum = 0.0;
    for (int i = 0; i < self->base.bufsize; ++i)
    {
        self->base.data[i] = self->follow;
        sum += self->input->data[i] * self->input->data[i];
    }

#ifdef ASIG_USE_DOUBLE
    self->follow = sqrt(sum / self->base.bufsize);
#else
    self->follow = sqrtf(sum / self->base.bufsize);
#endif // ASIG_USE_DOUBLE
    self->base.postprocess(&self->base);
}

asig_stream *asig_rms_get_stream(asig_rms *self)
{
    return &self->base.stream;
}

asig_sample *asig_rms_get_data(asig_rms *self)
{
    return self->base.data;
}

asig_sample asig_rms_get_value(const asig_rms *self)
{
    return self->follow;
}
