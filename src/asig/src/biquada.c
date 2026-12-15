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

#include "biquada.h"

#include <limits.h>
#include <math.h>
#include <string.h>

static void biquada_filters(asig_biquada *self)
{
    asig_sample val;
    int i;
    const asig_sample *in = self->input->data;
    const asig_sample *b0 = self->b0->data;
    const asig_sample *b1 = self->b1->data;
    const asig_sample *b2 = self->b2->data;
    const asig_sample *a0 = self->a0->data;
    const asig_sample *a1 = self->a1->data;
    const asig_sample *a2 = self->a2->data;

    if (self->init == 1)
    {
        self->x1 = self->x2 = self->y1 = self->y2 = in[0];
        self->init = 0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        val = ( (b0[i] * in[i]) + (b1[i] * self->x1) + (b2[i] * self->x2) - (a1[i] * self->y1) - (a2[i] * self->y2) ) / a0[i];
        self->y2 = self->y1;
        self->base.data[i] = self->y1 = val;
        self->x2 = self->x1;
        self->x1 = in[i];
    }
}

static void biquada_select_mode(asig_biquada *self)
{

    self->process = biquada_filters;

}

static void process_callback(void *object)
{
    asig_biquada_process(object);
}

asig_status asig_biquada_init(
    asig_biquada *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_stream *b0,
    const asig_stream *b1,
    const asig_stream *b2,
    const asig_stream *a0,
    const asig_stream *a1,
    const asig_stream *a2,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_stream_is_valid(input, frames) ||
        !asig_stream_is_valid(b0, frames) ||
        !asig_stream_is_valid(b1, frames) ||
        !asig_stream_is_valid(b2, frames) ||
        !asig_stream_is_valid(a0, frames) ||
        !asig_stream_is_valid(a1, frames) ||
        !asig_stream_is_valid(a2, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->init = 1;
    self->input = input;
    self->b0 = b0;
    self->b1 = b1;
    self->b2 = b2;
    self->a0 = a0;
    self->a1 = a1;
    self->a2 = a2;
    biquada_select_mode(self);

    return ASIG_OK;
}

asig_status asig_biquada_init_from_server(
    asig_biquada *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_stream *b0,
    const asig_stream *b1,
    const asig_stream *b2,
    const asig_stream *a0,
    const asig_stream *a1,
    const asig_stream *a2,
    const asig_allocator *allocator
)
{
    return asig_biquada_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        b0,
        b1,
        b2,
        a0,
        a1,
        a2,
        allocator
    );
}

void asig_biquada_destroy(asig_biquada *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_biquada_process(asig_biquada *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_biquada_set_input(asig_biquada *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_biquada_set_b0(asig_biquada *self, const asig_stream *b0)
{
    if (!self || !self->base.data || !asig_stream_is_valid(b0, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->b0 = b0;

    return ASIG_OK;
}

asig_status asig_biquada_set_b1(asig_biquada *self, const asig_stream *b1)
{
    if (!self || !self->base.data || !asig_stream_is_valid(b1, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->b1 = b1;

    return ASIG_OK;
}

asig_status asig_biquada_set_b2(asig_biquada *self, const asig_stream *b2)
{
    if (!self || !self->base.data || !asig_stream_is_valid(b2, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->b2 = b2;

    return ASIG_OK;
}

asig_status asig_biquada_set_a0(asig_biquada *self, const asig_stream *a0)
{
    if (!self || !self->base.data || !asig_stream_is_valid(a0, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->a0 = a0;

    return ASIG_OK;
}

asig_status asig_biquada_set_a1(asig_biquada *self, const asig_stream *a1)
{
    if (!self || !self->base.data || !asig_stream_is_valid(a1, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->a1 = a1;

    return ASIG_OK;
}

asig_status asig_biquada_set_a2(asig_biquada *self, const asig_stream *a2)
{
    if (!self || !self->base.data || !asig_stream_is_valid(a2, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->a2 = a2;

    return ASIG_OK;
}

