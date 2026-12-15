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

#include "clip.h"

#include <math.h>
#include <string.h>

static void clip_transform_ii(asig_clip *self)
{
    asig_sample val;
    int i;
    const asig_sample *in = self->input->data;
    asig_sample mi = self->min;
    asig_sample ma = self->max;

    for (i = 0; i < self->base.bufsize; i++)
    {
        val = in[i];

        if (val < mi)
        {
            self->base.data[i] = mi;
        }
        else if (val > ma)
        {
            self->base.data[i] = ma;
        }
        else
        {
            self->base.data[i] = val;
        }
    }
}

static void clip_transform_ai(asig_clip *self)
{
    asig_sample val, mini;
    int i;
    const asig_sample *in = self->input->data;
    const asig_sample *mi = self->min_stream->data;
    asig_sample ma = self->max;

    for (i = 0; i < self->base.bufsize; i++)
    {
        val = in[i];
        mini = mi[i];

        if (val < mini)
        {
            self->base.data[i] = mini;
        }
        else if (val > ma)
        {
            self->base.data[i] = ma;
        }
        else
        {
            self->base.data[i] = val;
        }
    }
}

static void clip_transform_ia(asig_clip *self)
{
    asig_sample val, maxi;
    int i;
    const asig_sample *in = self->input->data;
    asig_sample mi = self->min;
    const asig_sample *ma = self->max_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        val = in[i];
        maxi = ma[i];

        if (val < mi)
        {
            self->base.data[i] = mi;
        }
        else if (val > maxi)
        {
            self->base.data[i] = maxi;
        }
        else
        {
            self->base.data[i] = val;
        }
    }
}

static void clip_transform_aa(asig_clip *self)
{
    asig_sample val, mini, maxi;
    int i;
    const asig_sample *in = self->input->data;
    const asig_sample *mi = self->min_stream->data;
    const asig_sample *ma = self->max_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        val = in[i];
        mini = mi[i];
        maxi = ma[i];

        if (val < mini)
        {
            self->base.data[i] = mini;
        }
        else if (val > maxi)
        {
            self->base.data[i] = maxi;
        }
        else
        {
            self->base.data[i] = val;
        }
    }
}


static void select_kernel(asig_clip *self)
{
    /* Lower/upper bound control modes index the processing kernel. */
    static void (*const kernels[2][2])(asig_clip *) = {
        {clip_transform_ii, clip_transform_ia},
        {clip_transform_ai, clip_transform_aa}
    };
    self->kernel = kernels[self->min_stream != NULL][self->max_stream != NULL];
}

static void process_callback(void *object)
{
    asig_clip_process(object);
}

asig_status asig_clip_init(
    asig_clip *self,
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
    self->min = -1;
    self->max = 1;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_clip_init_from_server(
    asig_clip *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_clip_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_clip_destroy(asig_clip *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_clip_set_input(asig_clip *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize) ||
        input->data == self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_clip_set_min(asig_clip *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->min = value;
    self->min_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_clip_set_min_stream(asig_clip *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->min_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_clip_set_max(asig_clip *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->max = value;
    self->max_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_clip_set_max_stream(asig_clip *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->max_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

void asig_clip_process(asig_clip *self)
{
    self->kernel(self);
    self->base.postprocess(&self->base);
}
