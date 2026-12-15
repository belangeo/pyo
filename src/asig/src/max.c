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

#include "max.h"

#include <math.h>
#include <string.h>

static void max_process_i(asig_max *self)
{
    int i;
    const asig_sample *in = self->input->data;
    asig_sample cp = self->comp;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = in[i] > cp ? in[i] : cp;
    }
}

static void max_process_a(asig_max *self)
{
    int i;
    const asig_sample *in = self->input->data;
    const asig_sample *cp = self->comp_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = in[i] > cp[i] ? in[i] : cp[i];
    }
}


static void select_kernel(asig_max *self)
{
    self->kernel = self->comp_stream ? max_process_a : max_process_i;
}

static void process_callback(void *object)
{
    asig_max_process(object);
}

asig_status asig_max_init(
    asig_max *self,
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

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_stream_is_valid(input, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input = input;
    self->comp = 0.5;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_max_init_from_server(
    asig_max *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_max_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_max_destroy(asig_max *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_max_set_input(asig_max *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize) ||
        input->data == self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_max_set_comp(asig_max *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->comp = value;
    self->comp_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_max_set_comp_stream(asig_max *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->comp_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

void asig_max_process(asig_max *self)
{
    self->kernel(self);
    self->base.postprocess(&self->base);
}
