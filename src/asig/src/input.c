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

#include "input.h"

#include <string.h>

/* Validate live descriptor dimensions without requiring capture to be available. */
static int source_is_valid(const asig_input_buffer *input)
{
    return input && asig_input_buffer_size_is_valid(input->frames, input->channels);
}

static void process_callback(void *object)
{
    asig_input_process(object);
}

asig_status asig_input_init(
    asig_input *self,
    double sample_rate,
    int frames,
    const asig_input_buffer *input,
    int channel,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!source_is_valid(input))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input = input;
    self->input_channels = input->channels;
    self->channel = channel;

    return ASIG_OK;
}

asig_status asig_input_init_from_server(
    asig_input *self,
    const asig_server *server,
    const asig_input_buffer *input,
    int channel,
    const asig_allocator *allocator
)
{
    return asig_input_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        channel,
        allocator
    );
}

void asig_input_process(asig_input *self)
{
    const asig_input_buffer *input = self->input;
    if (!source_is_valid(input) || !input->data || input->channels != self->input_channels)
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
    }
    else if (self->channel >= 0 && self->channel < self->input_channels)
    {
        int frames = input->frames < self->base.bufsize ? input->frames : self->base.bufsize;
        for (int i = 0; i < frames; i++)
        {
            self->base.data[i] = input->data[(size_t)i * self->input_channels + self->channel];
        }

        for (int i = frames; i < self->base.bufsize; i++)
        {
            self->base.data[i] = 0;
        }
    }

    self->base.postprocess(&self->base);
}

asig_status asig_input_set_source(asig_input *self, const asig_input_buffer *input)
{
    if (!self || !self->base.data || !source_is_valid(input))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;
    self->input_channels = input->channels;

    return ASIG_OK;
}

void asig_input_destroy(asig_input *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}
