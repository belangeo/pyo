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

#include "lookup.h"
#include "oscillator_internal.h"

static asig_sample lookup_clip(asig_sample x)
{
    if (x < -1.0)
    {
        return -1.0;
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

static void lookup_readframes_a(asig_lookup *self)
{
    int i;
    asig_sample ph, fpart;
    ptrdiff_t ipart;
    asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;

    const asig_sample *pha = self->index_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        ph = (lookup_clip(pha[i]) * 0.495 + 0.5) * size;
        if (!isfinite(ph))
        {
            ph = 0;
        }

        ipart = oscillator_offset(ph);
        fpart = ph - ipart;
        self->base.data[i] = tablelist[ipart] + (tablelist[ipart + 1] - tablelist[ipart]) * fpart;
    }
}

static void select_mode(asig_lookup *self)
{
    self->process = lookup_readframes_a;
}

static void process_callback(void *object)
{
    asig_lookup_process(object);
}

asig_status asig_lookup_init(
    asig_lookup *self,
    double sample_rate,
    int frames,
    const asig_table *table,
    const asig_stream *index_stream,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!oscillator_table_valid(table) || !asig_stream_is_valid(index_stream, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->table = table;
    self->index_stream = index_stream;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_lookup_init_from_server(
    asig_lookup *self,
    const asig_server *server,
    const asig_table *table,
    const asig_stream *index_stream,
    const asig_allocator *allocator
)
{
    return asig_lookup_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        table,
        index_stream,
        allocator
    );
}

void asig_lookup_process(asig_lookup *self)
{
    if (oscillator_table_valid(self->table))
    {
        self->process(self);
    }
    else
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
    }

    self->base.postprocess(&self->base);
}

void asig_lookup_destroy(asig_lookup *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_lookup_set_table(asig_lookup *self, const asig_table *table)
{
    if (!self || !self->base.data || !oscillator_table_valid(table))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->table = table;

    return ASIG_OK;
}

asig_status asig_lookup_set_index(asig_lookup *self, const asig_stream *source)
{
    if (!self || !self->base.data || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->index_stream = source;

    return ASIG_OK;
}
