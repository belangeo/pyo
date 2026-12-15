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

#include "port.h"

#include <limits.h>
#include <math.h>
#include <string.h>

static void port_direction(asig_port *self, asig_sample val)
{
    if (val == self->x1)
    {
        return;
    }
    else if (val > self->x1)
    {
        self->dir = 1;
    }
    else
    {
        self->dir = 0;
    }

    self->x1 = val;
}

static void port_filters_ii(asig_port *self)
{
    int i;
    const asig_sample *in = self->input->data;
    asig_sample risetime = self->risetime;
    asig_sample falltime = self->falltime;

    if (risetime < 0)
    {
        risetime = 0.0;
    }

    if (falltime < 0)
    {
        falltime = 0.0;
    }

    asig_sample risefactor = 1.0 / ((risetime + 0.00025) * self->base.sr);
    asig_sample fallfactor = 1.0 / ((falltime + 0.00025) * self->base.sr);
    asig_sample factors[2] = {fallfactor, risefactor};

    for (i = 0; i < self->base.bufsize; i++)
    {
        port_direction(self, in[i]);
        self->base.data[i] = self->y1 = self->y1 + (in[i] - self->y1) * factors[self->dir];
    }
}

static void port_filters_ai(asig_port *self)
{
    asig_sample risetime, risefactor;
    int i;
    const asig_sample *in = self->input->data;
    const asig_sample *rt = self->risetime_stream->data;
    asig_sample falltime = self->falltime;

    if (falltime < 0)
    {
        falltime = 0.0;
    }

    asig_sample fallfactor = 1.0 / ((falltime + 0.00025) * self->base.sr);

    for (i = 0; i < self->base.bufsize; i++)
    {
        port_direction(self, in[i]);
        risetime = rt[i];

        if (risetime < 0)
        {
            risetime = 0.0;
        }

        risefactor = (risetime + 0.00025) * self->base.sr;

        if (self->dir == 1)
        {
            self->base.data[i] = self->y1 = self->y1 + (in[i] - self->y1) / risefactor;
        }
        else
        {
            self->base.data[i] = self->y1 = self->y1 + (in[i] - self->y1) * fallfactor;
        }

    }
}

static void port_filters_ia(asig_port *self)
{
    asig_sample falltime, fallfactor;
    int i;
    const asig_sample *in = self->input->data;
    const asig_sample *ft = self->falltime_stream->data;
    asig_sample risetime = self->risetime;

    if (risetime < 0)
    {
        risetime = 0.0;
    }

    asig_sample risefactor = 1.0 / ((risetime + 0.00025) * self->base.sr);

    for (i = 0; i < self->base.bufsize; i++)
    {
        port_direction(self, in[i]);
        falltime = ft[i];

        if (falltime < 0)
        {
            falltime = 0.0;
        }

        fallfactor = (falltime + 0.00025) * self->base.sr;

        if (self->dir == 1)
        {
            self->base.data[i] = self->y1 = self->y1 + (in[i] - self->y1) * risefactor;
        }
        else
        {
            self->base.data[i] = self->y1 = self->y1 + (in[i] - self->y1) / fallfactor;
        }

    }
}

static void port_filters_aa(asig_port *self)
{
    asig_sample risetime, falltime, risefactor, fallfactor;
    int i;
    const asig_sample *in = self->input->data;
    const asig_sample *rt = self->risetime_stream->data;
    const asig_sample *ft = self->falltime_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        port_direction(self, in[i]);
        risetime = rt[i];

        if (risetime < 0)
        {
            risetime = 0.0;
        }

        falltime = ft[i];

        if (falltime < 0)
        {
            falltime = 0.0;
        }

        risefactor = (risetime + 0.00025) * self->base.sr;
        fallfactor = (falltime + 0.00025) * self->base.sr;

        if (self->dir == 1)
        {
            self->base.data[i] = self->y1 = self->y1 + (in[i] - self->y1) / risefactor;
        }
        else
        {
            self->base.data[i] = self->y1 = self->y1 + (in[i] - self->y1) / fallfactor;
        }

    }
}

static void port_select_mode(asig_port *self)
{
    int procmode;
    procmode = (self->risetime_stream != NULL) + (self->falltime_stream != NULL) * 10;

    switch (procmode)
    {
        case 0:
            self->process = port_filters_ii;
            break;

        case 1:
            self->process = port_filters_ai;
            break;

        case 10:
            self->process = port_filters_ia;
            break;

        case 11:
            self->process = port_filters_aa;
            break;
    }

}

static void process_callback(void *object)
{
    asig_port_process(object);
}

asig_status asig_port_init(
    asig_port *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    asig_sample initial,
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

    self->y1 = 0.0;
    self->x1 = 0.0;
    self->dir = 1;
    self->risetime = 0.05;
    self->falltime = 0.05;
    self->x1 = self->y1 = initial;
    self->input = input;
    port_select_mode(self);

    return ASIG_OK;
}

asig_status asig_port_init_from_server(
    asig_port *self,
    const asig_server *server,
    const asig_stream *input,
    asig_sample initial,
    const asig_allocator *allocator
)
{
    return asig_port_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        initial,
        allocator
    );
}

void asig_port_destroy(asig_port *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_port_process(asig_port *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_port_set_input(asig_port *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_port_set_risetime(asig_port *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->risetime = value;
    self->risetime_stream = source;
    port_select_mode(self);

    return ASIG_OK;
}

asig_status asig_port_set_falltime(asig_port *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->falltime = value;
    self->falltime_stream = source;
    port_select_mode(self);

    return ASIG_OK;
}

