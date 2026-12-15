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

#include "pv_object.h"

#include <string.h>

asig_status asig_pv_object_resize(asig_pv_object *self, int size, int overlaps)
{
    if (!self || !asig_allocator_is_valid(&self->allocator) ||
        !asig_pv_stream_size_is_valid(self->bufsize, size, overlaps))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (self->samples && self->pv.size == size && self->pv.overlaps == overlaps)
    {
        memset(self->samples, 0, (size_t)overlaps * (size_t)size * sizeof(*self->samples));
        for (int i = 0; i < self->bufsize; i++)
        {
            self->count[i] = size - size / overlaps;
        }

        self->pv.valid = 1;
        return ASIG_OK;
    }

    size_t bins = (size_t)size / 2;
    size_t total = (size_t)overlaps * bins * 2;
    asig_sample **rows = self->allocator.alloc(self->allocator.context, (size_t)overlaps * 2 * sizeof(*rows));
    asig_sample *samples = self->allocator.alloc(self->allocator.context, total * sizeof(*samples));
    int *count = self->allocator.alloc(self->allocator.context, (size_t)self->bufsize * sizeof(*count));

    if (!rows || !samples || !count)
    {
        if (rows)
        {
            self->allocator.free(self->allocator.context, rows);
        }

        if (samples)
        {
            self->allocator.free(self->allocator.context, samples);
        }

        if (count)
        {
            self->allocator.free(self->allocator.context, count);
        }

        return ASIG_OUT_OF_MEMORY;
    }

    memset(samples, 0, total * sizeof(*samples));
    for (int row = 0; row < overlaps * 2; row++)
    {
        rows[row] = samples + (size_t)row * bins;
    }

    for (int i = 0; i < self->bufsize; i++)
    {
        count[i] = size - size / overlaps;
    }

    if (self->rows)
    {
        self->allocator.free(self->allocator.context, self->rows);
    }

    if (self->samples)
    {
        self->allocator.free(self->allocator.context, self->samples);
    }

    if (self->count)
    {
        self->allocator.free(self->allocator.context, self->count);
    }

    self->rows = rows;
    self->samples = samples;
    self->count = count;
    self->pv = (asig_pv_stream){self->sr, self->bufsize, size, overlaps, rows, rows + overlaps, count, 1};

    return ASIG_OK;
}

asig_status asig_pv_object_init(
    asig_pv_object *self,
    double sample_rate,
    int frames,
    int size,
    int overlaps,
    const asig_allocator *allocator,
    void (*process)(void *object),
    void *object
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    self->allocator = selected;
    if (!asig_allocator_is_valid(&self->allocator) || !asig_sample_rate_is_valid(sample_rate) ||
        !asig_pv_stream_size_is_valid(frames, size, overlaps))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->sr = sample_rate;
    self->bufsize = frames;
    asig_status status = asig_pv_object_resize(self, size, overlaps);
    if (status != ASIG_OK)
    {
        return status;
    }

    asig_stream_init(&self->stream, frames, NULL, process, object);

    return ASIG_OK;
}

void asig_pv_object_destroy(asig_pv_object *self)
{
    if (!self)
    {
        return;
    }

    if (self->stream.server)
    {
        asig_server_remove(self->stream.server, &self->stream);
    }

    if (self->rows)
    {
        self->allocator.free(self->allocator.context, self->rows);
    }

    if (self->samples)
    {
        self->allocator.free(self->allocator.context, self->samples);
    }

    if (self->count)
    {
        self->allocator.free(self->allocator.context, self->count);
    }

    memset(self, 0, sizeof(*self));
}
