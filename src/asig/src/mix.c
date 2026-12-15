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

#include "mix.h"

#include <limits.h>
#include <string.h>

/* Validate the complete prepared list before allocating or changing a connection. */
static int inputs_are_valid(const asig_stream *const *inputs, size_t count, int frames)
{
    if (frames <= 0 || count > INT_MAX || count > SIZE_MAX / sizeof(asig_stream *) || (count && !inputs))
    {
        return 0;
    }

    for (size_t source = 0; source < count; source++)
    {
        if (!asig_stream_is_valid(inputs[source], frames))
        {
            return 0;
        }
    }

    return 1;
}

static void process_callback(void *object)
{
    asig_mix_process(object);
}

asig_status asig_mix_init(
    asig_mix *self,
    double sample_rate,
    int frames,
    const asig_stream *const *inputs,
    size_t input_count,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!inputs_are_valid(inputs, input_count, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->scratch = selected.alloc(selected.context, (size_t)frames * sizeof(*self->scratch));
    if (!self->scratch)
    {
        asig_mix_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    status = asig_mix_set_inputs(self, inputs, input_count);
    if (status != ASIG_OK)
    {
        asig_mix_destroy(self);
    }

    return status;
}

asig_status asig_mix_init_from_server(
    asig_mix *self,
    const asig_server *server,
    const asig_stream *const *inputs,
    size_t input_count,
    const asig_allocator *allocator
)
{
    return asig_mix_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        inputs,
        input_count,
        allocator
    );
}

void asig_mix_process(asig_mix *self)
{
    memset(self->scratch, 0, (size_t)self->base.bufsize * sizeof(*self->scratch));
    for (size_t source = 0; source < self->input_count; source++)
    {
        const asig_sample *input = self->inputs[source]->data;
        for (int i = 0; i < self->base.bufsize; i++)
        {
            asig_sample old = self->scratch[i];
            self->scratch[i] = input[i] + old;
        }
    }

    memcpy(self->base.data, self->scratch, (size_t)self->base.bufsize * sizeof(*self->base.data));
    self->base.postprocess(&self->base);
}

asig_status asig_mix_set_inputs(asig_mix *self, const asig_stream *const *inputs, size_t input_count)
{
    if (!self || !self->base.data || !inputs_are_valid(inputs, input_count, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    const asig_stream **replacement = NULL;
    if (input_count)
    {
        replacement = self->base.allocator.alloc(self->base.allocator.context, input_count * sizeof(*replacement));
        if (!replacement)
        {
            return ASIG_OUT_OF_MEMORY;
        }

        memcpy(replacement, inputs, input_count * sizeof(*replacement));
    }

    if (self->inputs)
    {
        self->base.allocator.free(self->base.allocator.context, self->inputs);
    }

    self->inputs = replacement;
    self->input_count = input_count;

    return ASIG_OK;
}

void asig_mix_destroy(asig_mix *self)
{
    if (!self)
    {
        return;
    }

    if (self->inputs)
    {
        self->base.allocator.free(self->base.allocator.context, self->inputs);
    }

    if (self->scratch)
    {
        self->base.allocator.free(self->base.allocator.context, self->scratch);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}
