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

#include "print.h"
#include "utils_internal.h"

/* Render Print using the selected numerical control mode. */
static void kernel_process_time(asig_print *self)
{
    int i;
    const asig_sample *in = self->input_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (self->current_time >= self->time)
        {
            self->current_time = 0.0;

            if (self->reporter)
            {
                self->reporter(self->object, in[i]);
            }
        }

        self->current_time += self->sample_to_sec;
    }
}

/* Render Print using the selected numerical control mode. */
static void kernel_process_change(asig_print *self)
{
    int i;
    asig_sample inval;
    const asig_sample *in = self->input_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        inval = in[i];

        if (inval < (self->last_value - 0.00001) || inval > (self->last_value + 0.00001))
        {
            if (self->reporter)
            {
                self->reporter(self->object, inval);
            }

            self->last_value = inval;
        }
    }
}

/* Cache dispatch after a control or connection changes. */
static void select_process(asig_print *self)
{
    self->process = self->method == 1 ? kernel_process_change : kernel_process_time;
}

/* Native scheduler owner; no Python state enters the numerical object. */
static void process_callback(void *object)
{
    asig_print_process(object);
}

asig_status asig_print_init(asig_print *self, double sample_rate, int frames, const asig_allocator *allocator)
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

    self->time = .25;
    self->last_value = -99999;
    self->sample_to_sec = 1. / sample_rate;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_print_init_from_server(asig_print *self, const asig_server *server, const asig_allocator *allocator)
{
    return asig_print_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_print_process(asig_print *self)
{
    if (!self->input_stream)
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
        return;
    }

    self->process(self);
}

void asig_print_destroy(asig_print *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_print_set_input(asig_print *self, double value, const asig_stream *source)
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

asig_status asig_print_set_method(asig_print *self, int mode)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->method = mode == 1 ? 1 : 0;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_print_set_interval(asig_print *self, asig_sample seconds)
{
    if (!self || !isfinite(seconds))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->time = seconds;

    return ASIG_OK;
}

asig_status asig_print_set_reporter(asig_print *self, asig_print_reporter reporter, void *object)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->reporter = reporter;
    self->object = object;

    return ASIG_OK;
}
