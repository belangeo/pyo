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

#include "table_put.h"
#include "table_internal.h"

#include <limits.h>
#include <string.h>

/* Opaque native scheduling owner. */
static void process_callback(void *object)
{
    asig_table_put_process(object);
}

asig_status asig_table_put_init(
    asig_table_put *self,
    double sample_rate,
    int frames,
    asig_table *table,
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
    if (!table || !table->data || !asig_table_size_is_valid(table->size) ||
        !asig_stream_is_valid(input, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input = input;
    self->table = table;
    self->triggers = self->base.allocator.alloc(self->base.allocator.context, (size_t)frames * 1 * sizeof(asig_sample));
    if (!self->triggers)
    {
        asig_table_put_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->triggers, 0, (size_t)frames * 1 * sizeof(asig_sample));
    self->active = 1;

    return ASIG_OK;
}

void asig_table_put_destroy(asig_table_put *self)
{
    if (!self)
    {
        return;
    }

    if (self->triggers)
    {
        self->base.allocator.free(self->base.allocator.context, self->triggers);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_table_put_set_table(asig_table_put *self, asig_table *table)
{
    if (!self || !(table && table->data && asig_table_size_is_valid(table->size)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->table = table;

    return ASIG_OK;
}

asig_status asig_table_put_set_input(asig_table_put *self, const asig_stream *input)
{
    if (!self || !(asig_stream_is_valid(input, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

void asig_table_put_reset(asig_table_put *self)
{
    self->pointer = 0;
    self->active = 1;
}

void asig_table_put_process(asig_table_put *self)
{
    int i;
    ptrdiff_t size = (ptrdiff_t)self->table->size;
    const asig_sample *in = self->input->data;

    if (self->pointer > size)
    {
        self->pointer = size;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->triggers[i] = 0.0;
    }

    if (self->pointer >= size)
    {
        self->active = 0;
    }

    if (self->pointer >= size)
    {
        self->active = 0;
    }

    if (self->active == 1)
    {
        for (i = 0; i < self->base.bufsize; i++)
        {
            if (in[i] != self->last_value)
            {
                self->last_value = in[i];
                self->table->data[self->pointer++] = self->last_value;

                if (self->pointer >= size)
                {
                    self->active = 0;
                    self->triggers[i] = 1.0;
                    break;
                }
            }
        }
    }
}
