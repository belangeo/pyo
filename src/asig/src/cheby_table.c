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

#include "cheby_table.h"
#include "table_internal.h"
#include "window.h"

#include <limits.h>
#include <string.h>

asig_status asig_cheby_table_init(
    asig_cheby_table *self,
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

void asig_cheby_table_destroy(asig_cheby_table *self)
{
    if (self)
    {
        asig_data_table_destroy(&self->storage);
    }
}

asig_status asig_cheby_table_generate(asig_cheby_table *self, const asig_sample *amplitudes, size_t count)
{
    if (!self || !self->storage.table.data || self->storage.table.size < 2 || self->storage.table.size > INT_MAX / 2)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if ((count && !amplitudes) || count > INT_MAX)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    int j, ampsize, halfsize;
    ptrdiff_t i;
    asig_sample amplitude, val, ihalfsize, index, x;

    ampsize = (int)count;

    if (ampsize > 12)
    {
        ampsize = 12;
    }

    halfsize = ((ptrdiff_t)self->storage.table.size) / 2;
    ihalfsize = 1.0 / halfsize;

    x = 0.0;

    for (i = 0; i < ((ptrdiff_t)self->storage.table.size); i++)
    {
        val = 0;
        index = (i - halfsize) * ihalfsize;

        for (j = 0; j < ampsize; j++)
        {
            amplitude = amplitudes[j];

            switch (j)
            {
                case 0:
                    x = index;
                    break;

                case 1:
                    x = 2 * ASIG_POW(index, 2) - 1;
                    break;

                case 2:
                    x = 4 * ASIG_POW(index, 3) - 3 * index;
                    break;

                case 3:
                    x = 8 * ASIG_POW(index, 4) - 8 * ASIG_POW(index, 2) + 1;
                    break;

                case 4:
                    x = 16 * ASIG_POW(index, 5) - 20 * ASIG_POW(index, 3) + 5 * index;
                    break;

                case 5:
                    x = 32 * ASIG_POW(index, 6) - 48 * ASIG_POW(index, 4) + 18 * ASIG_POW(index, 2) - 1;
                    break;

                case 6:
                    x = 64 * ASIG_POW(index, 7) - 112 * ASIG_POW(index, 5) + 56 * ASIG_POW(index, 3) - 7 * index;
                    break;

                case 7:
                    x = 128 * ASIG_POW(index, 8) - 256 * ASIG_POW(index, 6) + 160 * ASIG_POW(index, 4)
                    - 32 * ASIG_POW(index, 2) + 1;
                    break;

                case 8:
                    x = 256 * ASIG_POW(index, 9) - 576 * ASIG_POW(index, 7) + 432 * ASIG_POW(index, 5)
                    - 120 * ASIG_POW(index, 3) + 9 * index;
                    break;

                case 9:
                    x = 512 * ASIG_POW(index, 10) - 1280 * ASIG_POW(index, 8) + 1120 * ASIG_POW(index, 6)
                    - 400 * ASIG_POW(index, 4) + 50 * ASIG_POW(index, 2) - 1;
                    break;

                case 10:
                    x = 1024 * ASIG_POW(index, 11) - 2816 * ASIG_POW(index, 9) + 2816 * ASIG_POW(index, 7)
                    - 1232 * ASIG_POW(index, 5) + 220 * ASIG_POW(index, 3) - 11 * index;
                    break;

                case 11:
                    x = 2048 * ASIG_POW(index, 12) - 6144 * ASIG_POW(index, 10) + 6912 * ASIG_POW(index, 8)
                    - 3584 * ASIG_POW(index, 6) + 840 * ASIG_POW(index, 4) - 72 * ASIG_POW(index, 2) + 1;
                    break;
            }

            val += x * amplitude;
        }

        self->storage.table.data[i] = val;
    }

    val = self->storage.table.data[((ptrdiff_t)self->storage.table.size) - 1];
    self->storage.table.data[((ptrdiff_t)self->storage.table.size)] = val;

    return ASIG_OK;
}

asig_status asig_cheby_table_normalization(asig_cheby_table *self, int sym, asig_sample *samps, size_t count)
{
    if (!self || !self->storage.table.data || !samps || count != self->storage.table.size / 2)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    ptrdiff_t i, halfsize = ((ptrdiff_t)self->storage.table.size) / 2;
    asig_sample maxval = 0.0;
    asig_sample val = 0.0, val2 = 0.0;
    asig_sample last = 0.0;

    if (sym == 0)
    {
        for (i = 0; i < ((ptrdiff_t)self->storage.table.size); i++)
        {
            if (self->storage.table.data[i] > maxval)
            {
                maxval = self->storage.table.data[i];
            }
        }

        if (maxval > 1.0)
        {
            for (i = 0; i < ((ptrdiff_t)self->storage.table.size); i++)
            {
                self->storage.table.data[i] /= maxval;
            }
        }

        maxval = -1;

        for (i = 0; i < halfsize; i++)
        {
            val = ASIG_FABS(self->storage.table.data[halfsize + i]);

            if (val > maxval)
            {
                maxval = val;
            }

            if (maxval > 0.0)
            {
                samps[i] = 1. - maxval;
            }
            else
            {
                samps[i] = -1.;
            }
        }
    }
    else
    {
        maxval = -1;

        for (i = 0; i < halfsize; i++)
        {
            val = ASIG_FABS(self->storage.table.data[halfsize - i]);
            val2 = ASIG_FABS(self->storage.table.data[halfsize + i]);

            if (val2 > val)
            {
                val = val2;
            }

            if (val > maxval)
            {
                maxval = val;
            }

            if (maxval > 0.0)
            {
                samps[i] = 1. / maxval;
            }
            else
            {
                samps[i] = -1.;
            }
        }
    }

    maxval = 0.0;

    for (i = 0; i < halfsize; i++)
    {
        val = samps[i];

        if (val > maxval)
        {
            maxval = val;
        }
    }

    for (i = 0; i < halfsize; i++)
    {
        val = samps[i];

        if (val == -1.0)
        {
            samps[i] = maxval;
        }
    }

    last = samps[0];

    for (i = 1; i < halfsize; i++)
    {
        last = samps[i] = samps[i] + (last - samps[i]) * 0.95;
    }

    return ASIG_OK;
}
