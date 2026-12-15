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

#include "voice_manager.h"

#include <limits.h>
#include <math.h>
#include <string.h>

static void process_callback(void *object)
{
    asig_voice_manager_process(object);
}

asig_status asig_voice_manager_set_sources(asig_voice_manager *self, const asig_stream *const *sources, size_t count)
{
    if (!self || !self->base.data || count > INT_MAX || count > SIZE_MAX / sizeof(*sources) || (count && !sources))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (size_t i = 0; i < count; i++)
    {
        if (!asig_stream_is_valid(sources[i], self->base.bufsize))
        {
            return ASIG_INVALID_ARGUMENT;
        }
    }

    const asig_stream **replacement = NULL;
    if (count)
    {
        replacement = self->base.allocator.alloc(self->base.allocator.context, count * sizeof(*replacement));
        if (!replacement)
        {
            return ASIG_OUT_OF_MEMORY;
        }

        memcpy(replacement, sources, count * sizeof(*replacement));
    }

    int *voices = NULL;
    if (count)
    {
        voices = self->base.allocator.alloc(self->base.allocator.context, count * sizeof(*voices));
        if (!voices)
        {
            self->base.allocator.free(self->base.allocator.context, replacement);
            return ASIG_OUT_OF_MEMORY;
        }

        memset(voices, 0, count * sizeof(*voices));
    }

    self->base.allocator.free(self->base.allocator.context, self->voices);
    self->voices = voices;
    self->base.allocator.free(self->base.allocator.context, self->sources);
    self->sources = replacement;
    self->source_count = count;

    return ASIG_OK;
}

asig_status asig_voice_manager_init(
    asig_voice_manager *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_stream *const *sources,
    size_t count,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_stream_is_valid(input, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    status = asig_voice_manager_set_sources(self, sources, count);
    if (status != ASIG_OK)
    {
        asig_voice_manager_destroy(self);
        return status;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_voice_manager_init_from_server(
    asig_voice_manager *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_stream *const *sources,
    size_t count,
    const asig_allocator *allocator
)
{
    return asig_voice_manager_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        sources,
        count,
        allocator
    );
}

void asig_voice_manager_process(asig_voice_manager *self)
{
    for (int i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = -1.0;
        for (size_t j = 0; j < self->source_count; j++)
        {
            if (self->sources[j]->data[i] == 1.0)
            {
                self->voices[j] = 0;
            }
        }

        if (self->input->data[i] == 1.0)
        {
            for (size_t j = 0; j < self->source_count; j++)
            {
                if (self->voices[j] == 0)
                {
                    self->base.data[i] = (asig_sample)j;
                    self->voices[j] = 1;
                    break;
                }
            }
        }
    }

    self->base.postprocess(&self->base);
}

asig_status asig_voice_manager_set_input(asig_voice_manager *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

void asig_voice_manager_destroy(asig_voice_manager *self)
{
    if (!self)
    {
        return;
    }

    if (self->sources)
    {
        self->base.allocator.free(self->base.allocator.context, self->sources);
    }

    if (self->voices)
    {
        self->base.allocator.free(self->base.allocator.context, self->voices);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}
