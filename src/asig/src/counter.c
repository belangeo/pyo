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

#include "counter.h"
#include "trig_internal.h"

static void kernel_generates(asig_counter *self)
{
    int i;
    const asig_sample *in = self->input_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (in[i] == 1)
        {
            self->value = (asig_sample)self->tmp;

            if (self->dir == 0)
            {
                self->tmp = trigger_increment(self->tmp);

                if (self->tmp >= self->max)
                {
                    self->tmp = self->min;
                }
            }
            else if (self->dir == 1)
            {
                self->tmp = trigger_decrement(self->tmp);

                if (self->tmp < self->min)
                {
                    self->tmp = trigger_decrement(self->max);
                }
            }
            else if (self->dir == 2)
            {
                self->tmp = self->direction > 0 ? trigger_increment(self->tmp) : trigger_decrement(self->tmp);

                if (self->tmp >= self->max)
                {
                    self->direction = -1;
                    self->tmp = trigger_decrement(trigger_decrement(self->max));
                }

                if (self->tmp <= self->min)
                {
                    self->direction = 1;
                    self->tmp = self->min;
                }
            }
        }

        self->base.data[i] = self->value;
    }
}

/* Cache scalar/audio mode selection independently of output arithmetic. */
static void select_process(asig_counter *self)
{
    self->process = kernel_generates;
}

/* Native stream callbacks carry the concrete object as an opaque owner. */
static void process_callback(void *object)
{
    asig_counter_process(object);
}

asig_status asig_counter_init(asig_counter *self, double sample_rate, int frames, const asig_allocator *allocator)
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

    self->max = 100;
    self->direction = 1;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_counter_init_from_server(
    asig_counter *self,
    const asig_server *server,
    const asig_allocator *allocator
)
{
    return asig_counter_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_counter_process(asig_counter *self)
{
    if (!self->input_stream)
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
        return;
    }

    self->process(self);
    self->base.postprocess(&self->base);
}

void asig_counter_destroy(asig_counter *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_counter_set_input(asig_counter *self, double value, const asig_stream *source)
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

asig_status asig_counter_configure(asig_counter *self, int64_t minimum, int64_t maximum, int direction)
{
    if (!self || direction < 0 || direction > 2)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->min = minimum;
    self->max = maximum;
    self->dir = direction;

    return ASIG_OK;
}

void asig_counter_reset(asig_counter *self, int64_t value, int use_default)
{
    self->tmp = use_default ? (self->dir == 1 ? trigger_decrement(self->max) : self->min) : value;
}
