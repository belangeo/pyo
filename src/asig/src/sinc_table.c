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

#include "sinc_table.h"
#include "table_internal.h"
#include "window.h"

#include <limits.h>
#include <string.h>

asig_status asig_sinc_table_init(
    asig_sinc_table *self,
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
        self->freq = ASIG_TWOPI;
    }

    return status;
}

void asig_sinc_table_destroy(asig_sinc_table *self)
{
    if (self)
    {
        asig_data_table_destroy(&self->storage);
    }
}

asig_status asig_sinc_table_generate(asig_sinc_table *self)
{
    if (!self || !self->storage.table.data || self->storage.table.size < 2 || self->storage.table.size > INT_MAX / 2)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (!isfinite(self->freq))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    ptrdiff_t i, half, halfMinusOne;
    asig_sample scl, val;

    half = ((ptrdiff_t)self->storage.table.size) / 2;

    if (self->windowed)
    {
        halfMinusOne = half - 1;

        for (i = 0; i < ((ptrdiff_t)self->storage.table.size); i++)
        {
            scl = (asig_sample)(i - half) / half * self->freq;

            if (scl == 0.0)
            {
                val = 1.0;
            }
            else
            {
                val = (ASIG_SIN(scl) / scl);
            }

            val *= 0.5 + (ASIG_COS(ASIG_TWOPI * (i - halfMinusOne) / ((ptrdiff_t)self->storage.table.size)) * 0.5);
            self->storage.table.data[i] = val;
        }
    }
    else
    {
        for (i = 0; i < ((ptrdiff_t)self->storage.table.size); i++)
        {
            scl = (asig_sample)(i - half) / half * self->freq;

            if (scl == 0.0)
            {
                val = 1.0;
            }
            else
            {
                val = (ASIG_SIN(scl) / scl);
            }

            self->storage.table.data[i] = val;
        }
    }

    self->storage.table.data[((ptrdiff_t)self->storage.table.size)] = self->storage.table.data[0];

    return ASIG_OK;
}
