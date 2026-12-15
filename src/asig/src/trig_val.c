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

#include "trig_val.h"
#include "trig_internal.h"

static void kernel_generate_i(asig_trig_val *self)
{
    int i;
    const asig_sample *in = self->input_stream->data;
    asig_sample val = self->value;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (in[i] == 1)
        {
            self->current_value = val;
        }

        self->base.data[i] = self->current_value;
    }
}

static void kernel_generate_a(asig_trig_val *self)
{
    int i;
    const asig_sample *in = self->input_stream->data;
    const asig_sample *val = self->value_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (in[i] == 1)
        {
            self->current_value = val[i];
        }

        self->base.data[i] = self->current_value;
    }
}

/* Cache scalar/audio mode selection independently of output arithmetic. */
static void select_process(asig_trig_val *self)
{
    if (self->value_stream == NULL)
    {
        self->process = kernel_generate_i;
    }
    else if (self->value_stream != NULL)
    {
        self->process = kernel_generate_a;
    }
}

/* Native stream callbacks carry the concrete object as an opaque owner. */
static void process_callback(void *object)
{
    asig_trig_val_process(object);
}

asig_status asig_trig_val_init(asig_trig_val *self, double sample_rate, int frames, const asig_allocator *allocator)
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

    self->value = 0;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_trig_val_init_from_server(
    asig_trig_val *self,
    const asig_server *server,
    const asig_allocator *allocator
)
{
    return asig_trig_val_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_trig_val_process(asig_trig_val *self)
{
    if (!self->input_stream)
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
        return;
    }

    self->process(self);
    self->base.postprocess(&self->base);
}

void asig_trig_val_destroy(asig_trig_val *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_trig_val_set_input(asig_trig_val *self, double value, const asig_stream *source)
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

asig_status asig_trig_val_set_value(asig_trig_val *self, double value, const asig_stream *source)
{
    if (!self || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->value = value;
    self->value_stream = source;
    select_process(self);

    return ASIG_OK;
}
