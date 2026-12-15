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

#include "average.h"

#include <limits.h>
#include <math.h>
#include <string.h>

static void average_process_i(asig_average *self)
{
    int i;

    const asig_sample *in = self->input->data;

    if (self->init)
    {
        for (i = 0; i < self->base.bufsize; i++)
        {
            if (self->init)
            {
                self->current_value -= (double)self->buffer[self->in_count];
                self->buffer[self->in_count] = in[i];
                self->current_value += (double)in[i];
                self->in_count++;

                if (self->in_count < self->half_size)
                {
                    self->base.data[i] = 0.0;
                }
                else
                {
                    self->base.data[i] = (asig_sample)(self->current_value * self->one_on_size);
                }

                if (self->in_count >= self->size)
                {
                    self->in_count = 0;
                    self->init = 0;
                }
            }
            else
            {
                self->current_value -= (double)self->buffer[self->in_count];
                self->buffer[self->in_count] = in[i];
                self->current_value += (double)in[i];
                self->in_count++;

                if (self->in_count >= self->size)
                {
                    self->in_count = 0;
                }

                self->base.data[i] = (asig_sample)(self->current_value * self->one_on_size);
            }
        }
    }
    else
    {
        for (i = 0; i < self->base.bufsize; i++)
        {
            self->current_value -= (double)self->buffer[self->in_count];
            self->buffer[self->in_count] = in[i];
            self->current_value += (double)in[i];
            self->in_count++;

            if (self->in_count >= self->size)
            {
                self->in_count = 0;
            }

            self->base.data[i] = (asig_sample)(self->current_value * self->one_on_size);
        }
    }
}

static void average_select_mode(asig_average *self)
{

    self->process = average_process_i;

}

static void process_callback(void *object)
{
    asig_average_process(object);
}

asig_status asig_average_set_size(asig_average *self, int size)
{
    if (!self || !self->base.data || size <= 0 || size > INT_MAX / 2 ||
        (size_t)size > (SIZE_MAX / sizeof(asig_sample) - 2) / 1)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    size_t count = (size_t)size * 1;
    asig_sample *storage = self->base.allocator.alloc(self->base.allocator.context, count * sizeof(*storage));
    if (!storage)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memset(storage, 0, count * sizeof(*storage));
    if (self->storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->storage);
    }

    self->storage = storage;
    self->buffer = storage;
    self->size = size;
    self->half_size = size / 2;
    self->one_on_size = 1.0 / (double)size;
    self->init = 1;
    self->in_count = 0;
    self->current_value = 0.0;

    return ASIG_OK;
}

asig_status asig_average_init(
    asig_average *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int size,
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

    self->size = 10;
    self->init = 1;
    self->in_count = 0;
    self->current_value = 0.0;
    self->size = size;
    self->input = input;
    status = asig_average_set_size(self, size);
    if (status != ASIG_OK)
    {
        asig_average_destroy(self);

        return status;
    }

    average_select_mode(self);

    return ASIG_OK;
}

asig_status asig_average_init_from_server(
    asig_average *self,
    const asig_server *server,
    const asig_stream *input,
    int size,
    const asig_allocator *allocator
)
{
    return asig_average_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        size,
        allocator
    );
}

void asig_average_destroy(asig_average *self)
{
    if (!self)
    {
        return;
    }

    if (self->storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->storage);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_average_process(asig_average *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_average_set_input(asig_average *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

