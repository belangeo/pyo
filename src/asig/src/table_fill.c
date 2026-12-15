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

#include "table_fill.h"
#include "oscillator_internal.h"

static void table_fill_compute_next_data_frame(asig_table_fill *self)
{
    int i;
    ptrdiff_t size = self->table->size;
    asig_sample *tablelist = self->table->data;
    const asig_sample *in = self->input_stream->data;

    if (self->pointer >= size || self->pointer < 0)
    {
        self->pointer = 0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        tablelist[self->pointer++] = in[i];

        if (self->pointer >= size)
        {
            self->pointer = 0;
        }

    }
}

static void select_mode(asig_table_fill *self)
{
    self->process = table_fill_compute_next_data_frame;
}

static void process_callback(void *object)
{
    asig_table_fill_process(object);
}

asig_status asig_table_fill_init(
    asig_table_fill *self,
    double sample_rate,
    int frames,
    asig_table *table,
    const asig_stream *input_stream,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!oscillator_table_valid(table) || !asig_stream_is_valid(input_stream, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->table = table;
    self->input_stream = input_stream;
    self->pointer = 0;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_table_fill_init_from_server(
    asig_table_fill *self,
    const asig_server *server,
    asig_table *table,
    const asig_stream *input_stream,
    const asig_allocator *allocator
)
{
    return asig_table_fill_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        table,
        input_stream,
        allocator
    );
}

void asig_table_fill_process(asig_table_fill *self)
{
    if (oscillator_table_valid(self->table))
    {
        self->process(self);
    }
    else
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
    }
}

void asig_table_fill_destroy(asig_table_fill *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_table_fill_set_table(asig_table_fill *self, asig_table *table)
{
    if (!self || !self->base.data || !oscillator_table_valid(table))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->table = table;

    return ASIG_OK;
}

asig_status asig_table_fill_set_input(asig_table_fill *self, const asig_stream *source)
{
    if (!self || !self->base.data || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input_stream = source;

    return ASIG_OK;
}

void asig_table_fill_reset(asig_table_fill *self)
{
    self->pointer = 0;
}
