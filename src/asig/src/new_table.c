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

#include "new_table.h"

#include <math.h>
#include <string.h>

/* Check rounding before converting duration to an allocation size. */
static int length_size(asig_sample length, double sampling_rate, size_t *size)
{
    asig_sample rate = (asig_sample)sampling_rate;
    double count = length * rate + 0.5;
    if (!isfinite(length) || !isfinite(count) || count < 1 || count >= (double)PTRDIFF_MAX)
    {
        return 0;
    }

    *size = (size_t)count;

    return asig_table_size_is_valid(*size);
}

asig_status asig_new_table_init(
    asig_new_table *self,
    asig_sample length,
    double sampling_rate,
    asig_sample feedback,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    size_t size;
    if (!length_size(length, sampling_rate, &size) || !isfinite(feedback))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_data_table_init(&self->storage, size, (asig_sample)sampling_rate, &selected);
    if (status == ASIG_OK)
    {
        self->length = length;
        self->storage.table.feedback = feedback < -1 ? -1 : feedback > 1 ? 1 : feedback;
    }

    return status;
}

void asig_new_table_destroy(asig_new_table *self)
{
    if (self)
    {
        asig_data_table_destroy(&self->storage);
    }
}

/* Commit checked dimensions while retaining guard samples and clearing the requested growth range. */
static asig_status resize_table(asig_new_table *self, size_t size, asig_sample length, int rounded_start)
{
    if (!self || !self->storage.table.data || !asig_table_size_is_valid(size))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    size_t old_size = self->storage.table.size;
    asig_sample guard = size <= old_size ? self->storage.table.data[size] : 0;
    asig_sample difference = length - self->length;
    asig_sample start_time = length - difference;
    asig_sample sample_rate = (asig_sample)self->storage.table.sampling_rate;
    double start = start_time * sample_rate + (rounded_start ? 0.5 : 0);
    asig_status status = asig_data_table_resize(&self->storage, size);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->length = length;
    if (size <= old_size)
    {
        self->storage.table.data[size] = guard;
    }

    if (difference > 0 && start >= 0 && start < (double)(size + 1))
    {
        size_t first = (size_t)start;
        memset(self->storage.table.data + first, 0, (size - first + 1) * sizeof(asig_sample));
    }

    return ASIG_OK;
}

asig_status asig_new_table_set_length(asig_new_table *self, asig_sample length)
{
    size_t size;
    if (!self || !length_size(length, self->storage.table.sampling_rate, &size))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    return resize_table(self, size, length, 1);
}

asig_status asig_new_table_set_size(asig_new_table *self, size_t size)
{
    if (!self || !self->storage.table.data || !asig_table_size_is_valid(size))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_sample length = size / (asig_sample)self->storage.table.sampling_rate;

    return resize_table(self, size, length, 0);
}
