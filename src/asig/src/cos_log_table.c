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

#include "cos_log_table.h"
#include "table_internal.h"
#include "window.h"

#include <limits.h>
#include <string.h>

asig_status asig_cos_log_table_init(
    asig_cos_log_table *self,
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

void asig_cos_log_table_destroy(asig_cos_log_table *self)
{
    if (self)
    {
        asig_data_table_destroy(&self->storage);
    }
}

asig_status asig_cos_log_table_generate(asig_cos_log_table *self, const asig_table_point *points, size_t count)
{
    if (!self || !self->storage.table.data || self->storage.table.size < 2 || self->storage.table.size > INT_MAX / 2)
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
    ptrdiff_t x1, y1;
    asig_sample x2, y2, range, logrange, logmin, ratio, low, high, mu;

    y1 = 0;
    y2 = 0.0;

    listsize = (ptrdiff_t)count;

    for (i = 0; i < (listsize - 1); i++)
    {
        x1 = points[i].position;
        x2 = points[i].value;
        y1 = points[i + 1].position;
        y2 = points[i + 1].value;

        if (x2 <= 0)
        {
            x2 = 0.000001;
        }

        if (y2 <= 0)
        {
            y2 = 0.000001;
        }

        if (x2 > y2)
        {
            low = y2;
            high = x2;
        }
        else
        {
            low = x2;
            high = y2;
        }

        steps = y1 - x1;

        if (steps <= 0)
        {
            return ASIG_INVALID_ARGUMENT;
        }

        range = high - low;
        logrange = ASIG_LOG10(high) - ASIG_LOG10(low);
        logmin = ASIG_LOG10(low);

        if (range == 0)
        {
            for (j = 0; j < steps; j++)
            {
                self->storage.table.data[x1 + j] = x2;
            }
        }
        else
        {
            for (j = 0; j < steps; j++)
            {
                mu = (asig_sample)j / steps;
                mu = (1.0 - ASIG_COS(mu *ASIG_PI)) * 0.5;
                mu = x2 * (1.0 - mu) + y2 * mu;
                ratio = (mu - low) / range;
                self->storage.table.data[x1 + j] = ASIG_POW(10, ratio * logrange + logmin);
            }
        }
    }

    if (y1 < (((ptrdiff_t)self->storage.table.size) - 1))
    {
        self->storage.table.data[y1] = y2;

        for (i = y1; i < ((ptrdiff_t)self->storage.table.size); i++)
        {
            self->storage.table.data[i + 1] = 0.0;
        }

        self->storage.table.data[((ptrdiff_t)self->storage.table.size)] = 0.0;
    }
    else
    {
        self->storage.table.data[((ptrdiff_t)self->storage.table.size) - 1] = y2;
        self->storage.table.data[((ptrdiff_t)self->storage.table.size)] = y2;
    }

    return ASIG_OK;
}
