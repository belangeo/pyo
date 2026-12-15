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

#include "input_fader.h"

#include <math.h>
#include <string.h>

/* Select the original square-root conversion at sample precision. */
#ifdef ASIG_USE_DOUBLE
#define FADER_SQRT sqrt
#else
#define FADER_SQRT sqrtf
#endif // ASIG_USE_DOUBLE

static void asig_input_fader_process_only_first(asig_input_fader *self)
{
    int i;
    const asig_sample *in = self->inputs[0]->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = in[i];
    }
}

static void asig_input_fader_process_only_second(asig_input_fader *self)
{
    int i;
    const asig_sample *in = self->inputs[1]->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = in[i];
    }
}

static void asig_input_fader_process_one(asig_input_fader *self)
{
    int i;
    asig_sample sclfade, val;
    const asig_sample *in1 = self->inputs[0]->data;
    const asig_sample *in2 = self->inputs[1]->data;

    val = 0.0;
    sclfade = 1. / self->fade_time;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (self->current_time < self->fade_time)
        {
            val = FADER_SQRT(self->current_time * sclfade);
            self->current_time += self->sample_to_sec;
        }
        else
        {
            val = 1.;
        }

        self->base.data[i] = in1[i] * val + in2[i] * (1 - val);
    }

    if (val == 1.)
    {
        self->process = asig_input_fader_process_only_first;
    }

}

static void asig_input_fader_process_two(asig_input_fader *self)
{
    int i;
    asig_sample sclfade, val;
    const asig_sample *in1 = self->inputs[0]->data;
    const asig_sample *in2 = self->inputs[1]->data;

    val = 0.0;
    sclfade = 1. / self->fade_time;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (self->current_time < self->fade_time)
        {
            val = FADER_SQRT(self->current_time * sclfade);
            self->current_time += self->sample_to_sec;
        }
        else
        {
            val = 1.;
        }

        self->base.data[i] = in2[i] * val + in1[i] * (1 - val);
    }

    if (val == 1.)
    {
        self->process = asig_input_fader_process_only_second;
    }
}

static void process_callback(void *object)
{
    asig_input_fader_process(object);
}

asig_status asig_input_fader_init(
    asig_input_fader *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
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

    self->inputs[0] = input;
    self->fade_time = .05;
    self->sample_to_sec = 1. / sample_rate;
    self->process = asig_input_fader_process_only_first;

    return ASIG_OK;
}

asig_status asig_input_fader_init_from_server(
    asig_input_fader *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_input_fader_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_input_fader_process(asig_input_fader *self)
{
    self->process(self);
}

asig_status asig_input_fader_set_input(asig_input_fader *self, const asig_stream *input, asig_sample fade_time)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    int next = (self->switcher + 1) % 2;
    self->inputs[next] = input;
    self->switcher = next;
    self->current_time = 0;
    self->fade_time = fade_time == 0 ? (asig_sample).0001 : fade_time;
    self->process = next == 0 ? asig_input_fader_process_one : asig_input_fader_process_two;

    return ASIG_OK;
}

asig_status asig_input_fader_set_source(asig_input_fader *self, int slot, const asig_stream *input)
{
    if (!self || !self->base.data || slot < 0 || slot > 1 || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->inputs[slot] = input;

    return ASIG_OK;
}

void asig_input_fader_destroy(asig_input_fader *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}
