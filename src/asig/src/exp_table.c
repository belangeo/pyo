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

#include "exp_table.h"
#include "table_internal.h"
#include "window.h"

#include <limits.h>
#include <string.h>

asig_status asig_exp_table_init(
    asig_exp_table *self,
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

    asig_status status = asig_data_table_init(&self->storage, size, sampling_rate, &selected);
    if (status == ASIG_OK)
    {
        self->exp = 10;
        self->inverse = 1;
    }

    return status;
}

void asig_exp_table_destroy(asig_exp_table *self)
{
    if (self)
    {
        asig_data_table_destroy(&self->storage);
    }
}

asig_status asig_exp_table_generate(asig_exp_table *self, const asig_table_point *points, size_t count)
{
    if (!self || !self->storage.table.data || self->storage.table.size < 2 || self->storage.table.size > INT_MAX / 2)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (!isfinite(self->exp))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (!points || count < 2 || count > self->storage.table.size + 1)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (size_t i = 0; i < count; i++)
    {
        if (points[i].position < 0 || (size_t)points[i].position > self->storage.table.size ||
            (i && points[i].position <= points[i - 1].position))
        {
            return ASIG_INVALID_ARGUMENT;
        }
    }

    ptrdiff_t i, j, steps;
    ptrdiff_t listsize;
    ptrdiff_t x1, x2;
    asig_sample y1, y2, range, inc, pointer, scl;

    for (i = 0; i < ((ptrdiff_t)self->storage.table.size); i++)
    {
        self->storage.table.data[i] = 0.0;
    }

    listsize = (ptrdiff_t)count;

    y1 = y2 = 0.0;

    for (i = 0; i < (listsize - 1); i++)
    {
        x1 = points[i].position;
        x2 = points[i + 1].position;
        y1 = points[i].value;
        y2 = points[i + 1].value;

        range = y2 - y1;
        steps = x2 - x1;

        if (steps <= 0)
        {
            return ASIG_INVALID_ARGUMENT;
        }

        inc = 1.0 / steps;
        pointer = 0.0;

        if (self->inverse == 1)
        {
            if (range >= 0)
            {
                for (j = 0; j < steps; j++)
                {
                    scl = ASIG_POW(pointer, self->exp);
                    self->storage.table.data[x1 + j] = scl * range + y1;
                    pointer += inc;
                }
            }
            else
            {
                for (j = 0; j < steps; j++)
                {
                    scl = 1.0 - ASIG_POW(1.0 - pointer, self->exp);
                    self->storage.table.data[x1 + j] = scl * range + y1;
                    pointer += inc;
                }
            }
        }
        else
        {
            for (j = 0; j < steps; j++)
            {
                scl = ASIG_POW(pointer, self->exp);
                self->storage.table.data[x1 + j] = scl * range + y1;
                pointer += inc;
            }
        }
    }

    self->storage.table.data[((ptrdiff_t)self->storage.table.size)] = y2;

    return ASIG_OK;
}
