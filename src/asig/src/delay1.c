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

#include "delay1.h"

#include <limits.h>
#include <math.h>
#include <string.h>

static void delay1_filters(asig_delay1 *self)
{
    int i;
    const asig_sample *in = self->input->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = self->x1;
        self->x1 = in[i];
    }
}

static void process_callback(void *object)
{
    asig_delay1_process(object);
}

asig_status asig_delay1_init(
    asig_delay1 *self,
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
    if (!asig_sample_rate_is_valid(sample_rate) || !asig_stream_is_valid(input, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_delay1_init_from_server(
    asig_delay1 *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_delay1_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_delay1_destroy(asig_delay1 *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_delay1_reset(asig_delay1 *self)
{
    self->x1 = 0;
}

asig_status asig_delay1_set_input(asig_delay1 *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize) || input->data == self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

void asig_delay1_process(asig_delay1 *self)
{
    delay1_filters(self);
    self->base.postprocess(&self->base);
}
