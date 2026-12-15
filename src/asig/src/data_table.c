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

#include "data_table.h"

#include <string.h>

asig_status asig_data_table_init(
    asig_data_table *self,
    size_t size,
    double sampling_rate,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    /* Preserve an allocator descriptor stored inside self before clearing it. */
    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));

    if (!asig_allocator_is_valid(&selected))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->allocator = selected;
    if (!asig_table_size_is_valid(size) || !asig_sample_rate_is_valid(sampling_rate))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_sample *data = self->allocator.alloc(self->allocator.context, (size + 1) * sizeof(*data));
    if (!data)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memset(data, 0, (size + 1) * sizeof(*data));
    asig_table_init(&self->table, data, size, sampling_rate);

    return ASIG_OK;
}

asig_status asig_data_table_init_from_server(
    asig_data_table *self,
    size_t size,
    const asig_server *server,
    const asig_allocator *allocator
)
{
    return asig_data_table_init(self, size, server ? asig_server_get_sample_rate(server) : 0, allocator);
}

void asig_data_table_destroy(asig_data_table *self)
{
    if (!self)
    {
        return;
    }

    if (self->table.data && self->allocator.free)
    {
        self->allocator.free(self->allocator.context, self->table.data);
    }

    memset(self, 0, sizeof(*self));
}

asig_status asig_data_table_resize(asig_data_table *self, size_t size)
{
    if (!self || !self->table.data || !asig_table_size_is_valid(size))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_sample *data = self->allocator.realloc(
        self->allocator.context,
        self->table.data,
        (size + 1) * sizeof(*data)
    );

    if (!data)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    if (size > self->table.size)
    {
        memset(data + self->table.size, 0, (size - self->table.size) * sizeof(*data));
    }

    self->table.data = data;
    self->table.size = size;
    self->table.pointer %= size;
    data[size] = data[0];
    
    return ASIG_OK;
}

