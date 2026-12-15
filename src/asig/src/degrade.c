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

#include "degrade.h"

#include <limits.h>
#include <math.h>
#include <string.h>

#ifdef ASIG_USE_DOUBLE
/* Preserve the selected precision for bit-depth scaling. */
#define DEGRADE_POW pow
#else
/* Preserve the selected precision for bit-depth scaling. */
#define DEGRADE_POW powf
#endif // ASIG_USE_DOUBLE

/* Only undefined integer conversions use the one-sample fallback. */
static int hold_count(double count)
{
    if (!isfinite(count) || count <= (double)INT_MIN - 1 || count >= (double)INT_MAX + 1)
    {
        return 1;
    }

    return (int)count;
}

/* Preserve the sample multiplication before the double addition and integer truncation. */
static asig_sample quantize(asig_sample input, asig_sample scale, asig_sample inverse)
{
    double scaled = input * scale + 0.5;
    if (!isfinite(scaled) || scaled <= (double)INT_MIN - 1 || scaled >= (double)INT_MAX + 1)
    {
        return 0;
    }

    int quantized = (int)scaled;

    return quantized * inverse;
}

static asig_sample bit_clip(asig_sample x)
{
    if (isnan(x))
    {
        return 16;
    }

    if (x < 1.0)
    {
        return 1.0;
    }
    else if (x > 32.0)
    {
        return 32.0;
    }
    else
    {
        return x;
    }
}

static asig_sample sr_clip(asig_sample x)
{
    if (isnan(x))
    {
        return 1;
    }

    /* Halve the sampling rate ten times at the lower endpoint. */
    if (x <= 0.0009765625)
    {
        return 0.0009765625;
    }
    else if (x > 1.0)
    {
        return 1.0;
    }
    else
    {
        return x;
    }
}

static void asig_degrade_transform_ii(asig_degrade *self)
{
    asig_sample bitscl, ibitscl, newsr;
    int i, nsamps;

    const asig_sample *in = self->input->data;
    asig_sample bit_depth = bit_clip(self->bit_depth);
    asig_sample sr_scale = sr_clip(self->sr_scale);

    bitscl = DEGRADE_POW(2.0, bit_depth - 1);
    ibitscl = 1.0 / bitscl;

    newsr = self->base.sr * sr_scale;
    nsamps = hold_count(self->base.sr / newsr);

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->samps_count++;

        if (self->samps_count >= nsamps)
        {
            self->samps_count = 0;
            self->value = quantize(in[i], bitscl, ibitscl);
        }

        self->base.data[i] = self->value;
    }
}

static void asig_degrade_transform_ai(asig_degrade *self)
{
    asig_sample bitscl, ibitscl, newsr;
    int i, nsamps;

    const asig_sample *in = self->input->data;
    const asig_sample *bit_depth = self->bit_depth_stream->data;
    asig_sample sr_scale = sr_clip(self->sr_scale);

    newsr = self->base.sr * sr_scale;
    nsamps = hold_count(self->base.sr / newsr);

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->samps_count++;

        if (self->samps_count >= nsamps)
        {
            self->samps_count = 0;
            bitscl = DEGRADE_POW(2.0, bit_clip(bit_depth[i]) - 1);
            ibitscl = 1.0 / bitscl;
            self->value = quantize(in[i], bitscl, ibitscl);
        }

        self->base.data[i] = self->value;
    }
}

static void asig_degrade_transform_ia(asig_degrade *self)
{
    asig_sample bitscl, ibitscl, newsr;
    int i, nsamps;

    const asig_sample *in = self->input->data;
    asig_sample bit_depth = bit_clip(self->bit_depth);
    const asig_sample *sr_scale = self->sr_scale_stream->data;

    bitscl = DEGRADE_POW(2.0, bit_depth - 1);
    ibitscl = 1.0 / bitscl;

    for (i = 0; i < self->base.bufsize; i++)
    {
        newsr = self->base.sr * sr_clip(sr_scale[i]);
        nsamps = hold_count(self->base.sr / newsr);
        self->samps_count++;

        if (self->samps_count >= nsamps)
        {
            self->samps_count = 0;
            self->value = quantize(in[i], bitscl, ibitscl);
        }

        self->base.data[i] = self->value;
    }
}

static void asig_degrade_transform_aa(asig_degrade *self)
{
    asig_sample bitscl, ibitscl, newsr;
    int i, nsamps;

    const asig_sample *in = self->input->data;
    const asig_sample *bit_depth = self->bit_depth_stream->data;
    const asig_sample *sr_scale = self->sr_scale_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        newsr = self->base.sr * sr_clip(sr_scale[i]);
        nsamps = hold_count(self->base.sr / newsr);
        self->samps_count++;

        if (self->samps_count >= nsamps)
        {
            self->samps_count = 0;
            bitscl = DEGRADE_POW(2.0, bit_clip(bit_depth[i]) - 1);
            ibitscl = 1.0 / bitscl;
            self->value = quantize(in[i], bitscl, ibitscl);
        }

        self->base.data[i] = self->value;
    }
}

static void select_kernel(asig_degrade *self)
{
    /* First dimension selects audio bit depth; second dimension selects audio rate scale. */
    static void (*const kernels[2][2])(asig_degrade *) = {
        {asig_degrade_transform_ii, asig_degrade_transform_ia},
        {asig_degrade_transform_ai, asig_degrade_transform_aa}
    };
    self->kernel = kernels[self->bit_depth_stream != NULL][self->sr_scale_stream != NULL];
}

static void process_callback(void *object)
{
    asig_degrade_process(object);
}

asig_status asig_degrade_init(
    asig_degrade *self,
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
    self->bit_depth = 16;
    self->sr_scale = 1;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_degrade_init_from_server(
    asig_degrade *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_degrade_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_degrade_destroy(asig_degrade *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_degrade_set_input(asig_degrade *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize) ||
        input->data == self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_degrade_set_bit_depth(asig_degrade *self, double value)
{
    if (!self || !self->base.data || isnan(value))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->bit_depth = value;
    self->bit_depth_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_degrade_set_bit_depth_stream(asig_degrade *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source &&
        (!asig_stream_is_valid(source, self->base.bufsize) || source->data == self->base.data)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->bit_depth_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_degrade_set_sr_scale(asig_degrade *self, double value)
{
    if (!self || !self->base.data || isnan(value))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->sr_scale = value;
    self->sr_scale_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_degrade_set_sr_scale_stream(asig_degrade *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source &&
        (!asig_stream_is_valid(source, self->base.bufsize) || source->data == self->base.data)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->sr_scale_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

void asig_degrade_process(asig_degrade *self)
{
    self->kernel(self);
    self->base.postprocess(&self->base);
}
