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

#include "curve_table.h"
#include "table_internal.h"
#include "window.h"

#include <limits.h>
#include <string.h>

asig_status asig_curve_table_init(
    asig_curve_table *self,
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

void asig_curve_table_destroy(asig_curve_table *self)
{
    if (self)
    {
        asig_data_table_destroy(&self->storage);
    }
}

asig_status asig_curve_table_generate(asig_curve_table *self, const asig_table_point *points, size_t count)
{
    if (!self || !self->storage.table.data || self->storage.table.size < 2 || self->storage.table.size > INT_MAX / 2)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (!isfinite(self->tension))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (!isfinite(self->bias))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (!points || count < 2 || count > self->storage.table.size + 1 ||
        count > SIZE_MAX / sizeof(ptrdiff_t) - 2 || count > SIZE_MAX / sizeof(asig_sample) - 2)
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
    asig_sample y0, y1, y2, y3;
    asig_sample m0, m1, mu, mu2, mu3;
    asig_sample a0, a1, a2, a3;

    listsize = (ptrdiff_t)count;

    ptrdiff_t *times = self->storage.allocator.alloc(self->storage.allocator.context, (count + 2) * sizeof(*times));
    asig_sample *values = self->storage.allocator.alloc(self->storage.allocator.context, (count + 2) * sizeof(*values));
    if (!times || !values)
    {
        self->storage.allocator.free(self->storage.allocator.context, times);
        self->storage.allocator.free(self->storage.allocator.context, values);

        return ASIG_OUT_OF_MEMORY;
    }

    for (i = 0; i < ((ptrdiff_t)self->storage.table.size); i++)
    {
        self->storage.table.data[i] = 0.0;
    }

    for (i = 0; i < listsize; i++)
    {
        times[i + 1] = points[i].position;
        values[i + 1] = points[i].value;
    }

    // sets imaginary points
    times[0] = times[1] - times[2];

    if (values[1] < values[2])
    {
        values[0] = values[1] - values[2];
    }
    else
    {
        values[0] = values[1] + values[2];
    }

    ptrdiff_t endP = listsize + 1;
    times[endP] = times[endP - 2] - times[endP - 1];

    if (values[endP - 2] < values[endP - 1])
    {
        values[endP] = values[endP - 1] + values[endP - 2];
    }
    else
    {
        values[endP] = values[endP - 1] - values[endP - 2];
    }

    for (i = 1; i < listsize; i++)
    {
        x1 = times[i];
        x2 = times[i + 1];
        y0 = values[i - 1];
        y1 = values[i];
        y2 = values[i + 1];
        y3 = values[i + 2];

        steps = x2 - x1;

        for (j = 0; j < steps; j++)
        {
            mu = (asig_sample)j / steps;
            mu2 = mu * mu;
            mu3 = mu2 * mu;
            m0 = (y1 - y0) * (1.0 + self->bias) * (1.0 - self->tension) / 2.0;
            m0 += (y2 - y1) * (1.0 - self->bias) * (1.0 - self->tension) / 2.0;
            m1 = (y2 - y1) * (1.0 + self->bias) * (1.0 - self->tension) / 2.0;
            m1 += (y3 - y2) * (1.0 - self->bias) * (1.0 - self->tension) / 2.0;
            a0 = 2.0 *mu3 - 3.0 *mu2 + 1.0;
            a1 = mu3 - 2.0 *mu2 + mu;
            a2 = mu3 - mu2;
            a3 = -2.0 *mu3 + 3.0 *mu2;

            self->storage.table.data[x1 + j] = (a0 *y1 + a1 *m0 + a2 *m1 + a3 *y2);
        }
    }

    self->storage.table.data[self->storage.table.size] = self->storage.table.data[self->storage.table.size - 1];

    self->storage.allocator.free(self->storage.allocator.context, times);
    self->storage.allocator.free(self->storage.allocator.context, values);

    return ASIG_OK;
}
