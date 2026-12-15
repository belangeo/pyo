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

#include "table_morph.h"
#include "table_internal.h"

#include <limits.h>
#include <string.h>

/* Opaque native scheduling owner. */
static void process_callback(void *object)
{
    asig_table_morph_process(object);
}

asig_status asig_table_morph_init(
    asig_table_morph *self,
    double sample_rate,
    int frames,
    asig_table *table,
    const asig_stream *input,
    const asig_table *const * sources,
    size_t count,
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
    status = asig_table_morph_set_sources(self, sources, count);
    if (status != ASIG_OK)
    {
        asig_table_morph_destroy(self);
    }

    return status;
}

void asig_table_morph_destroy(asig_table_morph *self)
{
    if (!self)
    {
        return;
    }

    if (self->scratch)
    {
        self->base.allocator.free(self->base.allocator.context, self->scratch);
    }

    if (self->sources)
    {
        self->base.allocator.free(self->base.allocator.context, self->sources);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_table_morph_set_table(asig_table_morph *self, asig_table *table)
{
    if (!self || !(table && table->data && asig_table_size_is_valid(table->size)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->table = table;

    return ASIG_OK;
}

asig_status asig_table_morph_set_input(asig_table_morph *self, const asig_stream *input)
{
    if (!self || !(asig_stream_is_valid(input, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_table_morph_set_sources(asig_table_morph *self, const asig_table *const * sources, size_t count)
{
    if (!self || !sources || count < 2 || count > INT_MAX || count > SIZE_MAX / sizeof(*sources))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (size_t i = 0; i < count; i++)
    {
        if (!sources[i] || !sources[i]->data || !asig_table_size_is_valid(sources[i]->size))
        {
            return ASIG_INVALID_ARGUMENT;
        }
    }

    const asig_table **copy = self->base.allocator.alloc(self->base.allocator.context, count * sizeof(*copy));
    if (!copy)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memcpy(copy, sources, count * sizeof(*copy));
    self->base.allocator.free(self->base.allocator.context, self->sources);
    self->sources = copy;
    self->source_count = count;

    return ASIG_OK;
}

void asig_table_morph_process(asig_table_morph *self)
{
    asig_sample input = self->input->data[0];
    if (!isfinite(input))
    {
        return;
    }

    if (input < 0)
    {
        input = 0;
    }
    else if (input >= .999999)
    {
        input = .999999;
    }

    asig_sample interpolation = input * (self->source_count - 1);
    size_t index = (size_t)interpolation;
    const asig_table *first = self->sources[index], *second = self->sources[index + 1];
    size_t size = self->table->size;
    if (size > first->size)
    {
        size = first->size;
    }

    if (size > second->size)
    {
        size = second->size;
    }

    if (size > self->capacity)
    {
        void *scratch = self->base.allocator.realloc(
            self->base.allocator.context,
            self->scratch,
            size * sizeof(asig_sample)
        );
        if (!scratch)
        {
            return;
        }

        self->scratch = scratch;
        self->capacity = size;
    }

    interpolation = ASIG_FMOD(interpolation, 1.0);
    asig_sample first_gain = 1. - interpolation;
    for (size_t i = 0; i < size; i++)
    {
        self->scratch[i] = first->data[i] *first_gain + second->data[i] * interpolation;
    }

    size_t offset = 0;
    while (offset < size)
    {
        int frames = size - offset > INT_MAX ? INT_MAX : (int)(size - offset);
        asig_table_record_chunk(self->table, self->scratch + offset, frames);
        offset += (size_t)frames;
    }
}
