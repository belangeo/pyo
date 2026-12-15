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

#include "math_atan2.h"

#include <math.h>
#include <string.h>

/* Preserve the precision-selected transcendental operation. */
#ifdef ASIG_USE_DOUBLE
#define BINARY_ATAN2 atan2
#else
#define BINARY_ATAN2 atan2f
#endif // ASIG_USE_DOUBLE

static void atan2_kernel_ii(asig_math_atan2 *self)
{
    int i;

    asig_sample b = self->b;
    asig_sample a = self->a;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = BINARY_ATAN2(b, a);
    }
}

static void atan2_kernel_ai(asig_math_atan2 *self)
{
    int i;

    const asig_sample *b = self->b_stream->data;
    asig_sample a = self->a;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = BINARY_ATAN2(b[i], a);
    }
}

static void atan2_kernel_ia(asig_math_atan2 *self)
{
    int i;

    asig_sample b = self->b;
    const asig_sample *a = self->a_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = BINARY_ATAN2(b, a[i]);
    }
}

static void atan2_kernel_aa(asig_math_atan2 *self)
{
    int i;

    const asig_sample *b = self->b_stream->data;
    const asig_sample *a = self->a_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = BINARY_ATAN2(b[i], a[i]);
    }
}

static void select_kernel(asig_math_atan2 *self)
{
    /* Index by the first and second controls' scalar/audio modes. */
    static void (*const kernels[2][2])(asig_math_atan2 *) = {
        {atan2_kernel_ii, atan2_kernel_ia},
        {atan2_kernel_ai, atan2_kernel_aa}
    };
    self->kernel = kernels[self->b_stream != NULL][self->a_stream != NULL];
}

static void atan2_callback(void *object)
{
    asig_math_atan2_process(object);
}

asig_status asig_math_atan2_init(
    asig_math_atan2 *self,
    double sample_rate,
    int frames,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, atan2_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->b = 1;
    self->a = 1;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_math_atan2_init_from_server(
    asig_math_atan2 *self,
    const asig_server *server,
    const asig_allocator *allocator
)
{
    return asig_math_atan2_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_math_atan2_process(asig_math_atan2 *self)
{
    self->kernel(self);
    self->base.postprocess(&self->base);
}

void asig_math_atan2_destroy(asig_math_atan2 *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_math_atan2_set_b(asig_math_atan2 *self, double value)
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

asig_status asig_math_atan2_set_b_stream(asig_math_atan2 *self, const asig_stream *source)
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

asig_status asig_math_atan2_set_a(asig_math_atan2 *self, double value)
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

asig_status asig_math_atan2_set_a_stream(asig_math_atan2 *self, const asig_stream *source)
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
