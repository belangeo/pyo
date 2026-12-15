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

#include "math_div.h"

#include <math.h>
#include <string.h>

static void div_kernel_ii(asig_math_div *self)
{
    int i;

    asig_sample a = self->a;
    asig_sample b = self->b;

    if (b < 0.0000000001 && b > -0.0000000001)
    {
        b = 0.0000000001;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = a / b;
    }
}

static void div_kernel_ai(asig_math_div *self)
{
    int i;

    const asig_sample *a = self->a_stream->data;
    asig_sample b = self->b;

    if (b < 0.0000000001 && b > -0.0000000001)
    {
        b = 0.0000000001;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = a[i] / b;
    }
}

static void div_kernel_ia(asig_math_div *self)
{
    int i;
    asig_sample b;

    asig_sample a = self->a;
    const asig_sample *bs = self->b_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        b = bs[i];

        if (b < 0.0000000001 && b > -0.0000000001)
        {
            b = 0.0000000001;
        }

        self->base.data[i] = a / b;
    }
}

static void div_kernel_aa(asig_math_div *self)
{
    int i;
    asig_sample a, b;

    const asig_sample *as = self->a_stream->data;
    const asig_sample *bs = self->b_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        a = as[i];
        b = bs[i];

        if (b < 0.0000000001 && b > -0.0000000001)
        {
            b = 0.0000000001;
        }

        self->base.data[i] = a / b;
    }
}

static void select_kernel(asig_math_div *self)
{
    /* Index by the first and second controls' scalar/audio modes. */
    static void (*const kernels[2][2])(asig_math_div *) = {
        {div_kernel_ii, div_kernel_ia},
        {div_kernel_ai, div_kernel_aa}
    };
    self->kernel = kernels[self->a_stream != NULL][self->b_stream != NULL];
}

static void div_callback(void *object)
{
    asig_math_div_process(object);
}

asig_status asig_math_div_init(asig_math_div *self, double sample_rate, int frames, const asig_allocator *allocator)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, div_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->a = 1;
    self->b = 1;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_math_div_init_from_server(
    asig_math_div *self,
    const asig_server *server,
    const asig_allocator *allocator
)
{
    return asig_math_div_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_math_div_process(asig_math_div *self)
{
    self->kernel(self);
    self->base.postprocess(&self->base);
}

void asig_math_div_destroy(asig_math_div *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_math_div_set_a(asig_math_div *self, double value)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->a = value;
    self->a_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_math_div_set_a_stream(asig_math_div *self, const asig_stream *source)
{
    if (!self || (source &&
        (!asig_stream_is_valid(source, self->base.bufsize) || source->data == self->base.data)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->a_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_math_div_set_b(asig_math_div *self, double value)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->b = value;
    self->b_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_math_div_set_b_stream(asig_math_div *self, const asig_stream *source)
{
    if (!self || (source &&
        (!asig_stream_is_valid(source, self->base.bufsize) || source->data == self->base.data)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->b_stream = source;
    select_kernel(self);

    return ASIG_OK;
}
