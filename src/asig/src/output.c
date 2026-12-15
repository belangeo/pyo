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

#include "output.h"

#include <string.h>

static void output_callback(void *object)
{
    asig_output_process(object);
}

asig_status asig_output_init(
    asig_output *self,
    double sample_rate,
    int frames,
    const asig_stream *source,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    /* Preserve an allocator descriptor embedded in self before clearing it. */
    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_allocator_is_valid(&selected) || !asig_stream_is_valid(source, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, output_callback, self);
    if (status == ASIG_OK)
    {
        self->source = source;
    }

    return status;
}

void asig_output_process(asig_output *self)
{
    memmove(self->base.data, self->source->data, (size_t)self->base.bufsize * sizeof(*self->base.data));
    self->base.postprocess(&self->base);
}

asig_status asig_output_set_source(asig_output *self, const asig_stream *source)
{
    if (!self || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->source = source;
    return ASIG_OK;
}

void asig_output_destroy(asig_output *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}
