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

#include "percent.h"
#include "trig_internal.h"

/* Draw from the explicitly connected or owned RNG word. */
static asig_sample uniform(asig_percent *self)
{

    return asig_random_uniform(self->random_state ? self->random_state : &self->seed);
}

static void kernel_generates_i(asig_percent *self)
{
    int i;
    asig_sample guess;
    const asig_sample *in = self->input_stream->data;
    asig_sample perc = self->percent;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = 0.0;

        if (in[i] == 1.0)
        {
            guess = uniform(self) * 100.0;

            if (guess <= perc)
            {
                self->base.data[i] = 1.0;
            }
        }
    }
}

static void kernel_generates_a(asig_percent *self)
{
    int i;
    asig_sample guess;
    const asig_sample *in = self->input_stream->data;
    const asig_sample *perc = self->percent_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = 0.0;

        if (in[i] == 1.0)
        {
            guess = uniform(self) * 100.0;

            if (guess <= perc[i])
            {
                self->base.data[i] = 1.0;
            }
        }
    }
}

/* Cache scalar/audio mode selection independently of output arithmetic. */
static void select_process(asig_percent *self)
{
    if (self->percent_stream == NULL)
    {
        self->process = kernel_generates_i;
    }
    else if (self->percent_stream != NULL)
    {
        self->process = kernel_generates_a;
    }
}

/* Native stream callbacks carry the concrete object as an opaque owner. */
static void process_callback(void *object)
{
    asig_percent_process(object);
}

asig_status asig_percent_init(asig_percent *self, double sample_rate, int frames, const asig_allocator *allocator)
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

    self->percent = 50;
    self->seed = 1;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_percent_init_from_server(
    asig_percent *self,
    const asig_server *server,
    const asig_allocator *allocator
)
{
    return asig_percent_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_percent_process(asig_percent *self)
{
    if (!self->input_stream)
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
        return;
    }

    self->process(self);
    self->base.postprocess(&self->base);
}

void asig_percent_destroy(asig_percent *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_percent_set_input(asig_percent *self, double value, const asig_stream *source)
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

asig_status asig_percent_set_percent(asig_percent *self, double value, const asig_stream *source)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value) || (source && !asig_stream_is_valid(
        source,
        self->base.bufsize
    )))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->percent = value;
    self->percent_stream = source;
    select_process(self);

    return ASIG_OK;
}

void asig_percent_set_random_state(asig_percent *self, uint32_t *state)
{
    self->random_state = state;
}
