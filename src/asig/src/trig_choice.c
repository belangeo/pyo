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

#include "trig_choice.h"
#include "trig_internal.h"

/* Draw from the explicitly connected or owned RNG word. */
static asig_sample uniform(asig_trig_choice *self)
{

    return asig_random_uniform(self->random_state ? self->random_state : &self->seed);
}

static void kernel_generate(asig_trig_choice *self)
{
    int i;
    const asig_sample *in = self->input_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (in[i] == 1)
        {
            self->time_count = 0;
            self->value = self->choice[random_choice_index(uniform(self), self->choice_count)];

            if (self->time <= 0.0)
            {
                self->current_value = self->value;
            }
            else
            {
                self->step_val = (self->value - self->current_value) / self->time_step;
            }
        }

        if (self->time_count == (self->time_step - 1))
        {
            self->current_value = self->value;
            self->time_count++;
        }
        else if (self->time_count < self->time_step)
        {
            self->current_value += self->step_val;
            self->time_count++;
        }

        self->base.data[i] = self->current_value;
    }
}

/* Cache scalar/audio mode selection independently of output arithmetic. */
static void select_process(asig_trig_choice *self)
{
    self->process = kernel_generate;
}

/* Native stream callbacks carry the concrete object as an opaque owner. */
static void process_callback(void *object)
{
    asig_trig_choice_process(object);
}

asig_status asig_trig_choice_init(
    asig_trig_choice *self,
    double sample_rate,
    int frames,
    const asig_allocator *allocator
)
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

    self->seed = 1;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_trig_choice_init_from_server(
    asig_trig_choice *self,
    const asig_server *server,
    const asig_allocator *allocator
)
{
    return asig_trig_choice_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_trig_choice_process(asig_trig_choice *self)
{
    if (!self->input_stream || !self->choice_count)
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
        return;
    }

    self->process(self);
    self->base.postprocess(&self->base);
}

void asig_trig_choice_destroy(asig_trig_choice *self)
{
    if (!self)
    {
        return;
    }

    if (self->choice)
    {
        self->base.allocator.free(self->base.allocator.context, self->choice);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_trig_choice_set_input(asig_trig_choice *self, double value, const asig_stream *source)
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

void asig_trig_choice_set_random_state(asig_trig_choice *self, uint32_t *state)
{
    self->random_state = state;
}

asig_status asig_trig_choice_set_port(asig_trig_choice *self, asig_sample seconds)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    double samples = seconds * self->base.sr;
    if (!isfinite(seconds) || !isfinite(samples) || samples <= (double)INT64_MIN || samples >= (double)INT64_MAX)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->time = seconds;
    self->time_step = seconds > 0 && samples < 1 ? 1 : (int64_t)samples;

    return ASIG_OK;
}

asig_status asig_trig_choice_set_choice(asig_trig_choice *self, const asig_sample *values, size_t count)
{
    if (!self || !values || !count || count > INT_MAX || count > SIZE_MAX / sizeof(*values))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_sample *copy = self->base.allocator.alloc(self->base.allocator.context, count * sizeof(*copy));
    if (!copy)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memcpy(copy, values, count * sizeof(*copy));
    self->base.allocator.free(self->base.allocator.context, self->choice);
    self->choice = copy;
    self->choice_count = (int)count;

    return ASIG_OK;
}
