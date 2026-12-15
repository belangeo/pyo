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

#include "delay.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Preserve valid interpolation, including fractional positions between -1 and zero. */
static asig_sample read_sample(asig_delay *self, asig_sample xind)
{
    if (!isfinite(xind) || xind <= -1 || (double)xind >= (double)LONG_MAX)
    {
        return 0;
    }

    long ind = (long)xind;
    if (ind > self->size)
    {
        return 0;
    }

    asig_sample frac = xind - ind;

    return self->buffer[ind] + (self->buffer[ind + 1] - self->buffer[ind]) * frac;
}

static void delay_process_ii(asig_delay *self)
{
    asig_sample val, xind;
    int i;

    asig_sample del = self->delay;
    asig_sample feed = self->feedback;

    if (isnan(del))
    {
        del = 0;
    }

    if (del < self->one_over_sr)
    {
        del = self->one_over_sr;
    }
    else if (del > self->max_delay)
    {
        del = self->max_delay;
    }

    asig_sample sampdel = del * self->base.sr;

    if (feed < 0)
    {
        feed = 0;
    }
    else if (feed > 1)
    {
        feed = 1;
    }

    const asig_sample *in = self->input->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        xind = self->in_count - sampdel;

        if (xind < 0)
        {
            xind += self->size;
        }

        val = read_sample(self, xind);
        self->base.data[i] = val;

        self->buffer[self->in_count] = in[i] + (val * feed);

        if (self->in_count == 0)
        {
            self->buffer[self->size] = self->buffer[self->in_count];
        }

        self->in_count++;

        if (self->in_count >= self->size)
        {
            self->in_count = 0;
        }
    }
}

static void delay_process_ai(asig_delay *self)
{
    asig_sample val, xind, sampdel, del;
    int i;

    const asig_sample *delobj = self->delay_stream->data;
    asig_sample feed = self->feedback;

    if (feed < 0)
    {
        feed = 0;
    }
    else if (feed > 1)
    {
        feed = 1;
    }

    const asig_sample *in = self->input->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        del = delobj[i];

        if (isnan(del))
        {
            del = 0;
        }

        if (del < self->one_over_sr)
        {
            del = self->one_over_sr;
        }
        else if (del > self->max_delay)
        {
            del = self->max_delay;
        }

        sampdel = del * self->base.sr;
        xind = self->in_count - sampdel;

        if (xind < 0)
        {
            xind += self->size;
        }

        val = read_sample(self, xind);
        self->base.data[i] = val;

        self->buffer[self->in_count] = in[i]  + (val * feed);

        if (self->in_count == 0)
        {
            self->buffer[self->size] = self->buffer[self->in_count];
        }

        self->in_count++;

        if (self->in_count >= self->size)
        {
            self->in_count = 0;
        }
    }
}

static void delay_process_ia(asig_delay *self)
{
    asig_sample val, xind, feed;
    int i;

    asig_sample del = self->delay;
    const asig_sample *fdb = self->feedback_stream->data;

    if (isnan(del))
    {
        del = 0;
    }

    if (del < self->one_over_sr)
    {
        del = self->one_over_sr;
    }
    else if (del > self->max_delay)
    {
        del = self->max_delay;
    }

    asig_sample sampdel = del * self->base.sr;

    const asig_sample *in = self->input->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        xind = self->in_count - sampdel;

        if (xind < 0)
        {
            xind += self->size;
        }

        val = read_sample(self, xind);
        self->base.data[i] = val;

        feed = fdb[i];

        if (feed < 0)
        {
            feed = 0;
        }
        else if (feed > 1)
        {
            feed = 1;
        }

        self->buffer[self->in_count] = in[i] + (val * feed);

        if (self->in_count == 0)
        {
            self->buffer[self->size] = self->buffer[self->in_count];
        }

        self->in_count++;

        if (self->in_count == self->size)
        {
            self->in_count = 0;
        }
    }
}

static void delay_process_aa(asig_delay *self)
{
    asig_sample val, xind, sampdel, feed, del;
    int i;

    const asig_sample *delobj = self->delay_stream->data;
    const asig_sample *fdb = self->feedback_stream->data;

    const asig_sample *in = self->input->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        del = delobj[i];

        if (isnan(del))
        {
            del = 0;
        }

        if (del < self->one_over_sr)
        {
            del = self->one_over_sr;
        }
        else if (del > self->max_delay)
        {
            del = self->max_delay;
        }

        sampdel = del * self->base.sr;
        xind = self->in_count - sampdel;

        if (xind < 0)
        {
            xind += self->size;
        }

        val = read_sample(self, xind);
        self->base.data[i] = val;

        feed = fdb[i];

        if (feed < 0)
        {
            feed = 0;
        }
        else if (feed > 1)
        {
            feed = 1;
        }

        self->buffer[self->in_count] = in[i] + (val * feed);

        if (self->in_count == 0)
        {
            self->buffer[self->size] = self->buffer[self->in_count];
        }

        self->in_count++;

        if (self->in_count == self->size)
        {
            self->in_count = 0;
        }
    }
}

static void process_callback(void *object)
{
    asig_delay_process(object);
}

asig_status asig_delay_init(
    asig_delay *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    double max_delay,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_sample_rate_is_valid(sample_rate) || !asig_stream_is_valid(input, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_sample maximum = (asig_sample)max_delay;
    asig_sample reciprocal = 1.0 / sample_rate;
    double length = maximum * sample_rate + 0.5;
    if (!isfinite(maximum) || maximum <= 0 || !isfinite(reciprocal) || reciprocal <= 0 ||
        !isfinite(length) || length < 1 ||
        length >= (double)LONG_MAX || length > (double)(SIZE_MAX / sizeof(asig_sample) - 2))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input = input;
    self->max_delay = maximum;
    self->one_over_sr = reciprocal;
    self->size = (long)length;
    self->delay = .25;
    self->buffer = selected.alloc(selected.context, ((size_t)self->size + 2) * sizeof(asig_sample));
    if (!self->buffer)
    {
        asig_delay_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->buffer, 0, ((size_t)self->size + 2) * sizeof(asig_sample));

    return ASIG_OK;
}

asig_status asig_delay_init_from_server(
    asig_delay *self,
    const asig_server *server,
    const asig_stream *input,
    double max_delay,
    const asig_allocator *allocator
)
{
    return asig_delay_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        max_delay,
        allocator
    );
}

void asig_delay_destroy(asig_delay *self)
{
    if (!self)
    {
        return;
    }

    if (self->buffer)
    {
        self->base.allocator.free(self->base.allocator.context, self->buffer);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_delay_reset(asig_delay *self)
{
    memset(self->buffer, 0, ((size_t)self->size + 2) * sizeof(asig_sample));
}

asig_status asig_delay_set_input(asig_delay *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize) || input->data == self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_delay_set_delay(asig_delay *self, double value)
{
    if (!self || !self->base.data || isnan(value))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->delay = value;
    self->delay_stream = NULL;

    return ASIG_OK;
}

asig_status asig_delay_set_delay_stream(asig_delay *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->delay_stream = source;

    return ASIG_OK;
}

asig_status asig_delay_set_feedback(asig_delay *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->feedback = value;
    self->feedback_stream = NULL;

    return ASIG_OK;
}

asig_status asig_delay_set_feedback_stream(asig_delay *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->feedback_stream = source;

    return ASIG_OK;
}

void asig_delay_process(asig_delay *self)
{
    if (self->feedback_stream)
    {
        if (self->delay_stream)
        {
            delay_process_aa(self);
        }
        else
        {
            delay_process_ia(self);
        }
    }
    else
    {
        if (self->delay_stream)
        {
            delay_process_ai(self);
        }
        else
        {
            delay_process_ii(self);
        }
    }

    self->base.postprocess(&self->base);
}
