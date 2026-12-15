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

#include "between.h"
#include "utils_internal.h"

/* Render Between using the selected numerical control mode. */
static void kernel_transform_ii(asig_between *self)
{
    asig_sample val;
    int i;
    const asig_sample *in = self->input_stream->data;
    asig_sample mi = self->min;
    asig_sample ma = self->max;

    for (i = 0; i < self->base.bufsize; i++)
    {
        val = in[i];

        if(val >= mi && val < ma)
        {
            self->base.data[i] = 1.0;
        }
        else
        {
            self->base.data[i] = 0.0;
        }
    }
}

/* Render Between using the selected numerical control mode. */
static void kernel_transform_ai(asig_between *self)
{
    asig_sample val;
    int i;
    const asig_sample *in = self->input_stream->data;
    const asig_sample *mi = self->min_stream->data;
    asig_sample ma = self->max;

    for (i = 0; i < self->base.bufsize; i++)
    {
        val = in[i];

        if(val >= mi[i] && val < ma)
        {
            self->base.data[i] = 1.0;
        }
        else
        {
            self->base.data[i] = 0.0;
        }
    }
}

/* Render Between using the selected numerical control mode. */
static void kernel_transform_ia(asig_between *self)
{
    asig_sample val;
    int i;
    const asig_sample *in = self->input_stream->data;
    asig_sample mi = self->min;
    const asig_sample *ma = self->max_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        val = in[i];

        if(val >= mi && val < ma[i])
        {
            self->base.data[i] = 1.0;
        }
        else
        {
            self->base.data[i] = 0.0;
        }
    }
}

/* Render Between using the selected numerical control mode. */
static void kernel_transform_aa(asig_between *self)
{
    asig_sample val;
    int i;
    const asig_sample *in = self->input_stream->data;
    const asig_sample *mi = self->min_stream->data;
    const asig_sample *ma = self->max_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        val = in[i];

        if(val >= mi[i] && val < ma[i])
        {
            self->base.data[i] = 1.0;
        }
        else
        {
            self->base.data[i] = 0.0;
        }
    }
}

/* Cache dispatch after a control or connection changes. */
static void select_process(asig_between *self)
{
    if (self->min_stream == NULL && self->max_stream == NULL)
    {
        self->process = kernel_transform_ii;
    }
    else if (self->min_stream != NULL && self->max_stream == NULL)
    {
        self->process = kernel_transform_ai;
    }
    else if (self->min_stream == NULL && self->max_stream != NULL)
    {
        self->process = kernel_transform_ia;
    }
    else if (self->min_stream != NULL && self->max_stream != NULL)
    {
        self->process = kernel_transform_aa;
    }
}

/* Native scheduler owner; no Python state enters the numerical object. */
static void process_callback(void *object)
{
    asig_between_process(object);
}

asig_status asig_between_init(asig_between *self, double sample_rate, int frames, const asig_allocator *allocator)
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

    self->min = 0;
    self->max = 1;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_between_init_from_server(
    asig_between *self,
    const asig_server *server,
    const asig_allocator *allocator
)
{
    return asig_between_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_between_process(asig_between *self)
{
    if (!self->input_stream)
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
        return;
    }

    self->process(self);
    self->base.postprocess(&self->base);
}

void asig_between_destroy(asig_between *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_between_set_input(asig_between *self, double value, const asig_stream *source)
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

asig_status asig_between_set_min(asig_between *self, double value, const asig_stream *source)
{
    if (!self || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->min = value;
    self->min_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_between_set_max(asig_between *self, double value, const asig_stream *source)
{
    if (!self || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->max = value;
    self->max_stream = source;
    select_process(self);

    return ASIG_OK;
}
