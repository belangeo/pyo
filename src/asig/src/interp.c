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

#include "interp.h"
#include "utils_internal.h"

/* Render Interp using the selected numerical control mode. */
static void kernel_filters_i(asig_interp *self)
{
    int i;
    const asig_sample *in = self->input_stream->data;
    const asig_sample *in2 = self->input2_stream->data;
    asig_sample inter = self->interp;

    if (inter < 0.0)
    {
        inter = 0.0;
    }
    else if (inter > 1.0)
    {
        inter = 1.0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = in[i] + (in2[i] - in[i]) * inter;
    }
}

/* Render Interp using the selected numerical control mode. */
static void kernel_filters_a(asig_interp *self)
{
    asig_sample amp1;
    int i;
    const asig_sample *in = self->input_stream->data;
    const asig_sample *in2 = self->input2_stream->data;
    const asig_sample *inter = self->interp_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        amp1 = inter[i];

        if (amp1 < 0.0)
        {
            amp1 = 0.0;
        }
        else if (amp1 > 1.0)
        {
            amp1 = 1.0;
        }

        self->base.data[i] = in[i] + (in2[i] - in[i]) * amp1;
    }
}

/* Cache dispatch after a control or connection changes. */
static void select_process(asig_interp *self)
{
    if (self->interp_stream == NULL)
    {
        self->process = kernel_filters_i;
    }
    else if (self->interp_stream != NULL)
    {
        self->process = kernel_filters_a;
    }
}

/* Native scheduler owner; no Python state enters the numerical object. */
static void process_callback(void *object)
{
    asig_interp_process(object);
}

asig_status asig_interp_init(asig_interp *self, double sample_rate, int frames, const asig_allocator *allocator)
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

    self->interp = 0.5;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_interp_init_from_server(asig_interp *self, const asig_server *server, const asig_allocator *allocator)
{
    return asig_interp_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_interp_process(asig_interp *self)
{
    if (!self->input_stream || !self->input2_stream)
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
        return;
    }

    self->process(self);
    self->base.postprocess(&self->base);
}

void asig_interp_destroy(asig_interp *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_interp_set_input(asig_interp *self, double value, const asig_stream *source)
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

asig_status asig_interp_set_input2(asig_interp *self, double value, const asig_stream *source)
{
    (void)value;
    if (!self || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input2_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_interp_set_interp(asig_interp *self, double value, const asig_stream *source)
{
    if (!self || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->interp = value;
    self->interp_stream = source;
    select_process(self);

    return ASIG_OK;
}
