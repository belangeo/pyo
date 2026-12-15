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

#include "multi_output.h"

#include <string.h>

int asig_multi_output_size_is_valid(int frames, size_t output_count)
{
    return frames > 0 && output_count > 0 && output_count <= SIZE_MAX / sizeof(asig_stream) &&
        output_count <= SIZE_MAX / sizeof(asig_sample) / (size_t)frames;
}

asig_status asig_multi_output_init(
    asig_multi_output *self,
    double sample_rate,
    int frames,
    size_t output_count,
    const asig_allocator *allocator,
    void (*process)(void *object),
    void *object
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    /* Preserve callbacks stored inside self before clearing the object. */
    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_allocator_is_valid(&selected) || !asig_sample_rate_is_valid(sample_rate) ||
        !asig_multi_output_size_is_valid(frames, output_count))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->allocator = selected;
    self->outputs = selected.alloc(selected.context, output_count * sizeof(*self->outputs));
    if (!self->outputs)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    self->samples = selected.alloc(selected.context, output_count * (size_t)frames * sizeof(*self->samples));
    if (!self->samples)
    {
        asig_multi_output_destroy(self);
        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->samples, 0, output_count * (size_t)frames * sizeof(*self->samples));

    self->sr = sample_rate;
    self->bufsize = frames;
    self->output_count = output_count;

    asig_stream_init(&self->stream, frames, NULL, process, object);
    for (size_t i = 0; i < output_count; i++)
    {
        asig_stream_init(&self->outputs[i], frames, self->samples + i * (size_t)frames, NULL, NULL);
    }

    return ASIG_OK;
}

const asig_stream *asig_multi_output_get_output(const asig_multi_output *self, size_t index)
{
    return self && self->outputs && index < self->output_count ? &self->outputs[index] : NULL;
}

void asig_multi_output_destroy(asig_multi_output *self)
{
    if (!self)
    {
        return;
    }

    if (self->stream.server)
    {
        asig_server_remove(self->stream.server, &self->stream);
    }

    if (self->samples)
    {
        self->allocator.free(self->allocator.context, self->samples);
    }

    if (self->outputs)
    {
        self->allocator.free(self->allocator.context, self->outputs);
    }

    memset(self, 0, sizeof(*self));
}
