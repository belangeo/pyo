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

#include "iter.h"
#include "trig_internal.h"

static void kernel_generate(asig_iter *self)
{
    const asig_sample *input = self->input_stream->data;
    for (int i = 0; i < self->base.bufsize; i++)
    {
        self->trigs_buffer[i] = 0;
        if (input[i] == 1)
        {
            if (self->choice_index >= self->choice_count || self->choice_index < 0)
            {
                self->choice_index = 0;
            }

            const asig_iter_value *entry = &self->choices[self->choice_index++];
            self->audio_value = entry->stream;
            if (!entry->stream)
            {
                self->value = entry->value;
            }

            if (self->choice_index == self->choice_count)
            {
                self->trigs_buffer[i] = 1;
            }
        }

        self->base.data[i] = self->audio_value ? self->audio_value->data[i] : self->value;
    }
}

/* Cache scalar/audio mode selection independently of output arithmetic. */
static void select_process(asig_iter *self)
{
    self->process = kernel_generate;
}

/* Native stream callbacks carry the concrete object as an opaque owner. */
static void process_callback(void *object)
{
    asig_iter_process(object);
}

asig_status asig_iter_init(asig_iter *self, double sample_rate, int frames, const asig_allocator *allocator)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->trigs_buffer = self->base.allocator.alloc(self->base.allocator.context, (size_t)frames * sizeof(asig_sample));
    if (!self->trigs_buffer)
    {
        asig_iter_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->trigs_buffer, 0, (size_t)frames * sizeof(asig_sample));
    asig_stream_init(&self->completion, frames, self->trigs_buffer, NULL, NULL);
    select_process(self);

    return ASIG_OK;
}

asig_status asig_iter_init_from_server(asig_iter *self, const asig_server *server, const asig_allocator *allocator)
{
    return asig_iter_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_iter_process(asig_iter *self)
{
    if (!self->input_stream || !self->choice_count)
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
        return;
    }

    self->process(self);
    self->base.postprocess(&self->base);
}

void asig_iter_destroy(asig_iter *self)
{
    if (!self)
    {
        return;
    }

    if (self->trigs_buffer)
    {
        self->base.allocator.free(self->base.allocator.context, self->trigs_buffer);
    }

    if (self->choices)
    {
        self->base.allocator.free(self->base.allocator.context, self->choices);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_iter_set_input(asig_iter *self, double value, const asig_stream *source)
{
    (void)value;
    if (!self || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_iter_set_choice(asig_iter *self, const asig_iter_value *values, size_t count)
{
    if (!self || !values || !count || count > INT_MAX || count > SIZE_MAX / sizeof(*values))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (size_t i = 0; i < count; i++)
    {
        if (values[i].stream && !asig_stream_is_valid(values[i].stream, self->base.bufsize))
        {
            return ASIG_INVALID_ARGUMENT;
        }
    }

    asig_iter_value *copy = self->base.allocator.alloc(self->base.allocator.context, count * sizeof(*copy));
    if (!copy)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memcpy(copy, values, count * sizeof(*copy));
    self->base.allocator.free(self->base.allocator.context, self->choices);
    self->choices = copy;
    self->choice_count = (int)count;

    return ASIG_OK;
}

void asig_iter_reset(asig_iter *self, int64_t index)
{
    self->choice_index = index >= 0 && index < self->choice_count ? (int)index : 0;
}
