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

#include "table_scan.h"
#include "oscillator_internal.h"

static void table_scan_readframes(asig_table_scan *self)
{
    int i;
    asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;

    if (self->pointer_pos >= size || self->pointer_pos < 0)
    {
        self->pointer_pos = 0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = tablelist[self->pointer_pos++];

        if (self->pointer_pos >= size)
        {
            self->pointer_pos = 0;
        }

    }
}

static void select_mode(asig_table_scan *self)
{
    self->process = table_scan_readframes;
}

static void process_callback(void *object)
{
    asig_table_scan_process(object);
}

asig_status asig_table_scan_init(
    asig_table_scan *self,
    double sample_rate,
    int frames,
    const asig_table *table,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!oscillator_table_valid(table))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->table = table;
    self->pointer_pos = 0;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_table_scan_init_from_server(
    asig_table_scan *self,
    const asig_server *server,
    const asig_table *table,
    const asig_allocator *allocator
)
{
    return asig_table_scan_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        table,
        allocator
    );
}

void asig_table_scan_process(asig_table_scan *self)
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

void asig_table_scan_destroy(asig_table_scan *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_table_scan_set_table(asig_table_scan *self, const asig_table *table)
{
    if (!self || !self->base.data || !oscillator_table_valid(table))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->table = table;

    return ASIG_OK;
}

void asig_table_scan_reset(asig_table_scan *self)
{
    self->pointer_pos = 0;

}
