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

#include "scale.h"
#include "utils_internal.h"

static asig_sample _scale_clip(asig_sample x, asig_sample min, asig_sample max)
{
    if (x < min)
    {
        return min;
    }
    else if (x > max)
    {
        return max;
    }
    else
    {
        return x;
    }
}

/* Render Scale using the selected numerical control mode. */
static void kernel_generate(asig_scale *self)
{
    int i, inrev, outrev;
    asig_sample tmp, inrange, outrange, normin;
    asig_sample in_min, in_max, out_min, out_max, exp;
    const asig_sample *in = self->input_stream->data;

    if (self->in_min_stream == NULL)
    {
        in_min = self->in_min;
    }
    else
    {
        in_min = self->in_min_stream->data[0];
    }

    if (self->in_max_stream == NULL)
    {
        in_max = self->in_max;
    }
    else
    {
        in_max = self->in_max_stream->data[0];
    }

    if (in_min < in_max)
    {
        inrev = 0;
    }
    else
    {
        tmp = in_min;
        in_min = in_max;
        in_max = tmp;
        inrev = 1;
    }

    inrange = in_max - in_min;

    if (self->out_min_stream == NULL)
    {
        out_min = self->out_min;
    }
    else
    {
        out_min = self->out_min_stream->data[0];
    }

    if (self->out_max_stream == NULL)
    {
        out_max = self->out_max;
    }
    else
    {
        out_max = self->out_max_stream->data[0];
    }

    if (out_min < out_max)
    {
        outrev = 0;
    }
    else
    {
        tmp = out_min;
        out_min = out_max;
        out_max = tmp;
        outrev = 1;
    }

    outrange = out_max - out_min;

    if (self->exp_stream == NULL)
    {
        exp = self->exp;
    }
    else
    {
        exp = self->exp_stream->data[0];
    }

    if (exp < 0.0)
    {
        exp = 0.0;
    }

    /* Handle case where input or output range equal 0 */
    if (inrange == 0.0 || outrange == 0.0)
    {
        for (i = 0; i < self->base.bufsize; i++)
        {
            self->base.data[i] = out_min;
        }
    }

    /* Linear scaling */
    else if (exp == 1.0)
    {
        if (inrev == 0 && outrev == 0)
        {
            for (i = 0; i < self->base.bufsize; i++)
            {
                normin = (_scale_clip(in[i], in_min, in_max) - in_min) / inrange;
                self->base.data[i] = normin * outrange + out_min;
            }
        }
        else if (inrev == 1 && outrev == 0)
        {
            for (i = 0; i < self->base.bufsize; i++)
            {
                normin = 1.0 - ((_scale_clip(in[i], in_min, in_max) - in_min) / inrange);
                self->base.data[i] = normin * outrange + out_min;
            }
        }
        else if (inrev == 0 && outrev == 1)
        {
            for (i = 0; i < self->base.bufsize; i++)
            {
                normin = (_scale_clip(in[i], in_min, in_max) - in_min) / inrange;
                self->base.data[i] = out_max - (normin * outrange);
            }
        }
        else if (inrev == 1 && outrev == 1)
        {
            for (i = 0; i < self->base.bufsize; i++)
            {
                normin = 1.0 - ((_scale_clip(in[i], in_min, in_max) - in_min) / inrange);
                self->base.data[i] = out_max - (normin * outrange);
            }
        }
    }

    /* Exponential scaling */
    else
    {
        if (inrev == 0 && outrev == 0)
        {
            for (i = 0; i < self->base.bufsize; i++)
            {
                normin = UTILS_POW((_scale_clip(in[i], in_min, in_max) - in_min) / inrange, exp);
                self->base.data[i] = normin * outrange + out_min;
            }
        }
        else if (inrev == 1 && outrev == 0)
        {
            for (i = 0; i < self->base.bufsize; i++)
            {
                normin = UTILS_POW(1.0 - ((_scale_clip(in[i], in_min, in_max) - in_min) / inrange), exp);
                self->base.data[i] = normin * outrange + out_min;
            }
        }
        else if (inrev == 0 && outrev == 1)
        {
            for (i = 0; i < self->base.bufsize; i++)
            {
                normin = UTILS_POW((_scale_clip(in[i], in_min, in_max) - in_min) / inrange, exp);
                self->base.data[i] = out_max - (normin * outrange);
            }
        }
        else if (inrev == 1 && outrev == 1)
        {
            for (i = 0; i < self->base.bufsize; i++)
            {
                normin = UTILS_POW(1.0 - ((_scale_clip(in[i], in_min, in_max) - in_min) / inrange), exp);
                self->base.data[i] = out_max - (normin * outrange);
            }
        }
    }
}

/* Cache dispatch after a control or connection changes. */
static void select_process(asig_scale *self)
{
    self->process = kernel_generate;
}

/* Native scheduler owner; no Python state enters the numerical object. */
static void process_callback(void *object)
{
    asig_scale_process(object);
}

asig_status asig_scale_init(asig_scale *self, double sample_rate, int frames, const asig_allocator *allocator)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->in_min = 0;
    self->in_max = 1;
    self->out_min = 0;
    self->out_max = 1;
    self->exp = 1;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_scale_init_from_server(asig_scale *self, const asig_server *server, const asig_allocator *allocator)
{
    return asig_scale_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_scale_process(asig_scale *self)
{
    if (!self->input_stream)
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
        return;
    }

    self->process(self);
    self->base.postprocess(&self->base);
}

void asig_scale_destroy(asig_scale *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_scale_set_input(asig_scale *self, double value, const asig_stream *source)
{
    (void)value;
    if (!self || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_scale_set_in_min(asig_scale *self, double value, const asig_stream *source)
{
    if (!self || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->in_min = value;
    self->in_min_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_scale_set_in_max(asig_scale *self, double value, const asig_stream *source)
{
    if (!self || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->in_max = value;
    self->in_max_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_scale_set_out_min(asig_scale *self, double value, const asig_stream *source)
{
    if (!self || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->out_min = value;
    self->out_min_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_scale_set_out_max(asig_scale *self, double value, const asig_stream *source)
{
    if (!self || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->out_max = value;
    self->out_max_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_scale_set_exp(asig_scale *self, double value, const asig_stream *source)
{
    if (!self || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->exp = value;
    self->exp_stream = source;
    select_process(self);

    return ASIG_OK;
}
