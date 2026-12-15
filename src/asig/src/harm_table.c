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

#include "harm_table.h"
#include "table_internal.h"
#include "window.h"

#include <limits.h>
#include <string.h>

asig_status asig_harm_table_init(
    asig_harm_table *self,
    size_t size,
    double sampling_rate,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (size < 2 || size > INT_MAX / 2)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    return asig_data_table_init(&self->storage, size, sampling_rate, &selected);
}

void asig_harm_table_destroy(asig_harm_table *self)
{
    if (self)
    {
        asig_data_table_destroy(&self->storage);
    }
}

asig_status asig_harm_table_generate(asig_harm_table *self, const asig_sample *amplitudes, size_t count)
{
    if (!self || !self->storage.table.data || self->storage.table.size < 2 || self->storage.table.size > INT_MAX / 2)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if ((count && !amplitudes) || count > INT_MAX)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    int j, ampsize;
    ptrdiff_t i;
    asig_sample factor, amplitude, val;

    ampsize = (int)count;

    factor = 1. / (((ptrdiff_t)self->storage.table.size) * 0.5) *ASIG_PI;

    for (i = 0; i < ((ptrdiff_t)self->storage.table.size); i++)
    {
        val = 0;

        for (j = 0; j < ampsize; j++)
        {
            amplitude = amplitudes[j];

            if (amplitude != 0.0)
            {
                val += ASIG_SIN((uint64_t)(j + 1) * (uint64_t)i * factor) * amplitude;
            }
        }

        self->storage.table.data[i] = val;
    }

    val = self->storage.table.data[0];
    self->storage.table.data[((ptrdiff_t)self->storage.table.size)] = val;

    return ASIG_OK;
}
