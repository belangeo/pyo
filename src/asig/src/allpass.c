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

#include "allpass.h"

#include <limits.h>
#include <math.h>
#include <string.h>

static void allpass_process_ii(asig_allpass *self)
{
    asig_sample val, xind, frac, omsqrf;
    int i, ind;

    asig_sample del = self->delay;
    asig_sample feed = self->feedback;

    if (del < 0.)
    {
        del = 0.;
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

    omsqrf = 1.0 - (feed * feed);

    const asig_sample *in = self->input->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        xind = self->in_count - sampdel;

        if (xind < 0)
        {
            xind += self->size;
        }

        if (!isfinite(xind) || xind < 0 || xind > self->size)
        {
            self->base.data[i] = 0;
            continue;
        }

        ind = (int)xind;
        frac = xind - ind;
        val = self->buffer[ind] + (self->buffer[ind + 1] - self->buffer[ind]) * frac;
        self->base.data[i] = val * omsqrf + in[i] * -feed;

        self->buffer[self->in_count] = in[i] + (val * feed);

        if (self->in_count == 0)
        {
            self->buffer[self->size] = self->buffer[0];
        }

        self->in_count++;

        if (self->in_count >= self->size)
        {
            self->in_count = 0;
        }

    }
}

static void allpass_process_ai(asig_allpass *self)
{
    asig_sample val, xind, frac, sampdel, del, omsqrf;
    int i, ind;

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

    omsqrf = 1.0 - (feed * feed);

    const asig_sample *in = self->input->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        del = delobj[i];

        if (del < 0.)
        {
            del = 0.;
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

        if (!isfinite(xind) || xind < 0 || xind > self->size)
        {
            self->base.data[i] = 0;
            continue;
        }

        ind = (int)xind;
        frac = xind - ind;
        val = self->buffer[ind] + (self->buffer[ind + 1] - self->buffer[ind]) * frac;
        self->base.data[i] = val * omsqrf + in[i] * -feed;

        self->buffer[self->in_count] = in[i]  + (val * feed);

        if (self->in_count == 0)
        {
            self->buffer[self->size] = self->buffer[0];
        }

        self->in_count++;

        if (self->in_count >= self->size)
        {
            self->in_count = 0;
        }

    }
}

static void allpass_process_ia(asig_allpass *self)
{
    asig_sample val, xind, frac, feed;
    int i, ind;

    asig_sample del = self->delay;
    const asig_sample *fdb = self->feedback_stream->data;

    if (del < 0.)
    {
        del = 0.;
    }
    else if (del > self->max_delay)
    {
        del = self->max_delay;
    }

    asig_sample sampdel = del * self->base.sr;

    const asig_sample *in = self->input->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        feed = fdb[i];

        if (feed < 0)
        {
            feed = 0;
        }
        else if (feed > 1)
        {
            feed = 1;
        }

        xind = self->in_count - sampdel;

        if (xind < 0)
        {
            xind += self->size;
        }

        if (!isfinite(xind) || xind < 0 || xind > self->size)
        {
            self->base.data[i] = 0;
            continue;
        }

        ind = (int)xind;
        frac = xind - ind;
        val = self->buffer[ind] + (self->buffer[ind + 1] - self->buffer[ind]) * frac;
        self->base.data[i] = val * (1.0 - (feed * feed)) + in[i] * -feed;

        self->buffer[self->in_count] = in[i] + (val * feed);

        if (self->in_count == 0)
        {
            self->buffer[self->size] = self->buffer[0];
        }

        self->in_count++;

        if (self->in_count == self->size)
        {
            self->in_count = 0;
        }

    }
}

static void allpass_process_aa(asig_allpass *self)
{
    asig_sample val, xind, frac, sampdel, feed, del;
    int i, ind;

    const asig_sample *delobj = self->delay_stream->data;
    const asig_sample *fdb = self->feedback_stream->data;

    const asig_sample *in = self->input->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        del = delobj[i];
        feed = fdb[i];

        if (feed < 0)
        {
            feed = 0;
        }
        else if (feed > 1)
        {
            feed = 1;
        }

        if (del < 0.)
        {
            del = 0.;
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

        if (!isfinite(xind) || xind < 0 || xind > self->size)
        {
            self->base.data[i] = 0;
            continue;
        }

        ind = (int)xind;
        frac = xind - ind;
        val = self->buffer[ind] + (self->buffer[ind + 1] - self->buffer[ind]) * frac;
        self->base.data[i] = val * (1.0 - (feed * feed)) + in[i] * -feed;

        self->buffer[self->in_count] = in[i] + (val * feed);

        if (self->in_count == 0)
        {
            self->buffer[self->size] = self->buffer[0];
        }

        self->in_count++;

        if (self->in_count == self->size)
        {
            self->in_count = 0;
        }

    }
}

static void allpass_select_mode(asig_allpass *self)
{
    int procmode;
    procmode = (self->delay_stream != NULL) + (self->feedback_stream != NULL) * 10;

    switch (procmode)
    {
        case 0:
            self->process = allpass_process_ii;
            break;

        case 1:
            self->process = allpass_process_ai;
            break;

        case 10:
            self->process = allpass_process_ia;
            break;

        case 11:
            self->process = allpass_process_aa;
            break;
    }

}

static void process_callback(void *object)
{
    asig_allpass_process(object);
}

static asig_status allpass_prepare(asig_allpass *self, int size)
{
    if (!self || !self->base.data || size <= 0 || size > INT_MAX / 2 ||
        (size_t)size > (SIZE_MAX / sizeof(asig_sample) - 2) / 1)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    size_t count = (size_t)size * 1 + 2;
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

    return ASIG_OK;
}

asig_status asig_allpass_init(
    asig_allpass *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    asig_sample max_delay,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_stream_is_valid(input, frames) ||
        !isfinite(max_delay) ||
        max_delay <= 0 ||
        !isfinite(sample_rate * max_delay) ||
        sample_rate * max_delay + 0.5 < 1 ||
        sample_rate * max_delay + 0.5 > INT_MAX / 2)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->max_delay = 1;
    self->in_count = 0;
    self->delay = 0;
    self->feedback = 0;
    self->max_delay = max_delay;
    self->input = input;
    status = allpass_prepare(self, (int)(self->max_delay * self->base.sr + 0.5));
    if (status != ASIG_OK)
    {
        asig_allpass_destroy(self);

        return status;
    }

    allpass_select_mode(self);

    return ASIG_OK;
}

asig_status asig_allpass_init_from_server(
    asig_allpass *self,
    const asig_server *server,
    const asig_stream *input,
    asig_sample max_delay,
    const asig_allocator *allocator
)
{
    return asig_allpass_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        max_delay,
        allocator
    );
}

void asig_allpass_destroy(asig_allpass *self)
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

void asig_allpass_process(asig_allpass *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_allpass_set_input(asig_allpass *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_allpass_set_delay(asig_allpass *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)) || (!source && isnan(value)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->delay = value;
    self->delay_stream = source;
    allpass_select_mode(self);

    return ASIG_OK;
}

asig_status asig_allpass_set_feedback(asig_allpass *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->feedback = value;
    self->feedback_stream = source;
    allpass_select_mode(self);

    return ASIG_OK;
}

