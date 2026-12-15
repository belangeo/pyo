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

#include "track_hold.h"
#include "utils_internal.h"

/* Render TrackHold using the selected numerical control mode. */
static void kernel_filters_i(asig_track_hold *self)
{
    asig_sample ctrl;
    int i;
    const asig_sample *in = self->input_stream->data;
    const asig_sample *ctrlsig = self->control_stream->data;
    asig_sample val = self->value;

    for (i = 0; i < self->base.bufsize; i++)
    {
        ctrl = ctrlsig[i];

        if (ctrl > (val - 0.0001) && ctrl < (val + 0.0001))
        {
            if (self->flag == 1)
            {
                self->current_value = in[i];
                self->flag = 0;
            }
        }
        else
        {
            self->current_value = in[i];
            self->flag = 1;
        }

        self->base.data[i] = self->current_value;
    }
}

/* Render TrackHold using the selected numerical control mode. */
static void kernel_filters_a(asig_track_hold *self)
{
    asig_sample ctrl, val;
    int i;
    const asig_sample *in = self->input_stream->data;
    const asig_sample *ctrlsig = self->control_stream->data;
    const asig_sample *valsig = self->value_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        ctrl = ctrlsig[i];
        val = valsig[i];

        if (ctrl > (val - 0.0001) && ctrl < (val + 0.0001))
        {
            if (self->flag == 1)
            {
                self->current_value = in[i];
                self->flag = 0;
            }
        }
        else
        {
            self->current_value = in[i];
            self->flag = 1;
        }

        self->base.data[i] = self->current_value;
    }
}

/* Cache dispatch after a control or connection changes. */
static void select_process(asig_track_hold *self)
{
    if (self->value_stream == NULL)
    {
        self->process = kernel_filters_i;
    }
    else if (self->value_stream != NULL)
    {
        self->process = kernel_filters_a;
    }
}

/* Native scheduler owner; no Python state enters the numerical object. */
static void process_callback(void *object)
{
    asig_track_hold_process(object);
}

asig_status asig_track_hold_init(
    asig_track_hold *self,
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

    self->flag = 1;
    self->value = 0;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_track_hold_init_from_server(
    asig_track_hold *self,
    const asig_server *server,
    const asig_allocator *allocator
)
{
    return asig_track_hold_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_track_hold_process(asig_track_hold *self)
{
    if (!self->input_stream || !self->control_stream)
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
        return;
    }

    self->process(self);
    self->base.postprocess(&self->base);
}

void asig_track_hold_destroy(asig_track_hold *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_track_hold_set_input(asig_track_hold *self, double value, const asig_stream *source)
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

asig_status asig_track_hold_set_control(asig_track_hold *self, double value, const asig_stream *source)
{
    (void)value;
    if (!self || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->control_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_track_hold_set_value(asig_track_hold *self, double value, const asig_stream *source)
{
    if (!self || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->value = value;
    self->value_stream = source;
    select_process(self);

    return ASIG_OK;
}
