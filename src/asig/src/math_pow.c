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

#include "math_pow.h"

#include <math.h>
#include <string.h>

/* Preserve the precision-selected transcendental operation. */
#ifdef ASIG_USE_DOUBLE
#define BINARY_POW pow
#else
#define BINARY_POW powf
#endif // ASIG_USE_DOUBLE

static void pow_kernel_ii(asig_math_pow *self)
{
    int i;

    asig_sample base = self->base_value;
    asig_sample exp = self->exponent;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = BINARY_POW(base, exp);
    }
}

static void pow_kernel_ai(asig_math_pow *self)
{
    int i;

    const asig_sample *base = self->base_stream->data;
    asig_sample exp = self->exponent;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = BINARY_POW(base[i], exp);
    }
}

static void pow_kernel_ia(asig_math_pow *self)
{
    int i;

    asig_sample base = self->base_value;
    const asig_sample *exp = self->exponent_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = BINARY_POW(base, exp[i]);
    }
}

static void pow_kernel_aa(asig_math_pow *self)
{
    int i;

    const asig_sample *base = self->base_stream->data;
    const asig_sample *exp = self->exponent_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = BINARY_POW(base[i], exp[i]);
    }
}

static void select_kernel(asig_math_pow *self)
{
    /* Index by the first and second controls' scalar/audio modes. */
    static void (*const kernels[2][2])(asig_math_pow *) = {
        {pow_kernel_ii, pow_kernel_ia},
        {pow_kernel_ai, pow_kernel_aa}
    };
    self->kernel = kernels[self->base_stream != NULL][self->exponent_stream != NULL];
}

static void pow_callback(void *object)
{
    asig_math_pow_process(object);
}

asig_status asig_math_pow_init(asig_math_pow *self, double sample_rate, int frames, const asig_allocator *allocator)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, pow_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->base_value = 10;
    self->exponent = 1;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_math_pow_init_from_server(
    asig_math_pow *self,
    const asig_server *server,
    const asig_allocator *allocator
)
{
    return asig_math_pow_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_math_pow_process(asig_math_pow *self)
{
    self->kernel(self);
    self->base.postprocess(&self->base);
}

void asig_math_pow_destroy(asig_math_pow *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_math_pow_set_base(asig_math_pow *self, double value)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->base_value = value;
    self->base_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_math_pow_set_base_stream(asig_math_pow *self, const asig_stream *source)
{
    if (!self || (source &&
        (!asig_stream_is_valid(source, self->base.bufsize) || source->data == self->base.data)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->base_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_math_pow_set_exponent(asig_math_pow *self, double value)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->exponent = value;
    self->exponent_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_math_pow_set_exponent_stream(asig_math_pow *self, const asig_stream *source)
{
    if (!self || (source &&
        (!asig_stream_is_valid(source, self->base.bufsize) || source->data == self->base.data)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->exponent_stream = source;
    select_kernel(self);

    return ASIG_OK;
}
