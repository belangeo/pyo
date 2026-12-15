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

#include "next_trig.h"
#include "trig_internal.h"

static void kernel_generates(asig_next_trig *self)
{
    int i;
    const asig_sample *in = self->input_stream->data;
    const asig_sample *in2 = self->input2_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = 0.0;

        if (self->gate == 1 && in[i] == 1.0)
        {
            self->base.data[i] = 1.0;
            self->gate = 0;
        }

        if (in2[i] == 1 && self->gate == 0)
        {
            self->gate = 1;
        }
    }
}

/* Cache scalar/audio mode selection independently of output arithmetic. */
static void select_process(asig_next_trig *self)
{
    self->process = kernel_generates;
}

/* Native stream callbacks carry the concrete object as an opaque owner. */
static void process_callback(void *object)
{
    asig_next_trig_process(object);
}

asig_status asig_next_trig_init(asig_next_trig *self, double sample_rate, int frames, const asig_allocator *allocator)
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

    select_process(self);

    return ASIG_OK;
}

asig_status asig_next_trig_init_from_server(
    asig_next_trig *self,
    const asig_server *server,
    const asig_allocator *allocator
)
{
    return asig_next_trig_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_next_trig_process(asig_next_trig *self)
{
    if (!self->input_stream || !self->input2_stream)
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
        return;
    }

    self->process(self);
    self->base.postprocess(&self->base);
}

void asig_next_trig_destroy(asig_next_trig *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_next_trig_set_input(asig_next_trig *self, double value, const asig_stream *source)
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

asig_status asig_next_trig_set_input2(asig_next_trig *self, double value, const asig_stream *source)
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
