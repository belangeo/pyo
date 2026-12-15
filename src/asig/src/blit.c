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

#include "blit.h"
#include "oscillator_internal.h"

static void blit_readframes_ii(asig_blit *self)
{
    asig_sample p, m, rate, val;
    int i, nHarms;

    asig_sample freq = self->freq;
    asig_sample hrms = self->harms;

    nHarms = oscillator_int(hrms);
    m = 2.0 * nHarms + 1.0;
    p = self->base.sr / freq;
    rate = PI / p;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (self->phase <= 0.0)
        {
            val = 1.0;
        }
        else
        {
            val = MYSIN(m * self->phase);
            val /= m * MYSIN(self->phase);
        }

        self->phase += rate;

        if (self->phase >= PI)
        {
            self->phase -= PI;
        }

        self->base.data[i] = val;
    }
}

static void blit_readframes_ai(asig_blit *self)
{
    asig_sample p, m, rate, val;
    int i, nHarms;

    const asig_sample *freq = self->freq_stream->data;
    asig_sample hrms = self->harms;

    nHarms = oscillator_int(hrms);
    m = 2.0 * nHarms + 1.0;

    for (i = 0; i < self->base.bufsize; i++)
    {
        p = self->base.sr / freq[i];
        rate = PI / p;

        if (self->phase <= 0.0)
        {
            val = 1.0;
        }
        else
        {
            val = MYSIN(m * self->phase);
            val /= m * MYSIN(self->phase);
        }

        self->phase += rate;

        if (self->phase >= PI)
        {
            self->phase -= PI;
        }

        self->base.data[i] = val;
    }
}

static void blit_readframes_ia(asig_blit *self)
{
    asig_sample p, m, rate, val;
    int i, nHarms;

    asig_sample freq = self->freq;
    const asig_sample *hrms = self->harms_stream->data;

    p = self->base.sr / freq;
    rate = PI / p;

    for (i = 0; i < self->base.bufsize; i++)
    {
        nHarms = oscillator_int(hrms[i]);
        m = 2.0 * nHarms + 1.0;

        if (self->phase <= 0.0)
        {
            val = 1.0;
        }
        else
        {
            val = MYSIN(m * self->phase);
            val /= m * MYSIN(self->phase);
        }

        self->phase += rate;

        if (self->phase >= PI)
        {
            self->phase -= PI;
        }

        self->base.data[i] = val;
    }
}

static void blit_readframes_aa(asig_blit *self)
{
    asig_sample p, m, rate, val;
    int i, nHarms;

    const asig_sample *freq = self->freq_stream->data;
    const asig_sample *hrms = self->harms_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        nHarms = oscillator_int(hrms[i]);
        m = 2.0 * nHarms + 1.0;
        p = self->base.sr / freq[i];
        rate = PI / p;

        if (self->phase <= 0.0)
        {
            val = 1.0;
        }
        else
        {
            val = MYSIN(m * self->phase);
            val /= m * MYSIN(self->phase);
        }

        self->phase += rate;

        if (self->phase >= PI)
        {
            self->phase -= PI;
        }

        self->base.data[i] = val;
    }
}

static void select_mode(asig_blit *self)
{
    if (self->freq_stream == NULL && self->harms_stream == NULL)
    {
        self->process = blit_readframes_ii;
    }

    if (self->freq_stream != NULL && self->harms_stream == NULL)
    {
        self->process = blit_readframes_ai;
    }

    if (self->freq_stream == NULL && self->harms_stream != NULL)
    {
        self->process = blit_readframes_ia;
    }

    if (self->freq_stream != NULL && self->harms_stream != NULL)
    {
        self->process = blit_readframes_aa;
    }

}

static void process_callback(void *object)
{
    asig_blit_process(object);
}

asig_status asig_blit_init(asig_blit *self, double sample_rate, int frames, const asig_allocator *allocator)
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

    self->freq = 100;
    self->harms = 40;
    self->phase = 0.0;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_blit_init_from_server(asig_blit *self, const asig_server *server, const asig_allocator *allocator)
{
    return asig_blit_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_blit_process(asig_blit *self)
{
    self->process(self);

    self->base.postprocess(&self->base);
}

void asig_blit_destroy(asig_blit *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_blit_set_freq(asig_blit *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = value;
    self->freq_stream = source;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_blit_set_harms(asig_blit *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->harms = value;
    self->harms_stream = source;
    select_mode(self);

    return ASIG_OK;
}
