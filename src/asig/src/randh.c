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

#include "randh.h"
#include "random_internal.h"

/* Draw a uniform value from the connected or owned RNG word. */
static asig_sample uniform(asig_randh *self)
{

    return asig_random_uniform(self->random_state ? self->random_state : &self->seed);
}

static void kernel_generate_iii(asig_randh *self)
{
    int i;
    asig_sample inc;
    asig_sample mi = self->min;
    asig_sample ma = self->max;
    asig_sample fr = self->freq;
    asig_sample range = ma - mi;
    inc = fr / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->time += inc;

        if (self->time < 0.0)
        {
            self->time += 1.0;
        }
        else if (self->time >= 1.0)
        {
            self->time -= 1.0;
            self->value = range *uniform(self) + mi;
        }

        self->base.data[i] = self->value;
    }
}

static void kernel_generate_aii(asig_randh *self)
{
    int i;
    asig_sample inc, range;
    asig_sample *mi = self->min_stream->data;
    asig_sample ma = self->max;
    asig_sample fr = self->freq;
    inc = fr / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        range = ma - mi[i];
        self->time += inc;

        if (self->time < 0.0)
        {
            self->time += 1.0;
        }
        else if (self->time >= 1.0)
        {
            self->time -= 1.0;
            self->value = range *uniform(self) + mi[i];
        }

        self->base.data[i] = self->value;
    }
}

static void kernel_generate_iai(asig_randh *self)
{
    int i;
    asig_sample inc, range;
    asig_sample mi = self->min;
    asig_sample *ma = self->max_stream->data;
    asig_sample fr = self->freq;
    inc = fr / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        range = ma[i] - mi;
        self->time += inc;

        if (self->time < 0.0)
        {
            self->time += 1.0;
        }
        else if (self->time >= 1.0)
        {
            self->time -= 1.0;
            self->value = range *uniform(self) + mi;
        }

        self->base.data[i] = self->value;
    }
}

static void kernel_generate_aai(asig_randh *self)
{
    int i;
    asig_sample inc, range;
    asig_sample *mi = self->min_stream->data;
    asig_sample *ma = self->max_stream->data;
    asig_sample fr = self->freq;
    inc = fr / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        range = ma[i] - mi[i];
        self->time += inc;

        if (self->time < 0.0)
        {
            self->time += 1.0;
        }
        else if (self->time >= 1.0)
        {
            self->time -= 1.0;
            self->value = range *uniform(self) + mi[i];
        }

        self->base.data[i] = self->value;
    }
}

static void kernel_generate_iia(asig_randh *self)
{
    int i;
    asig_sample inc;
    asig_sample mi = self->min;
    asig_sample ma = self->max;
    asig_sample *fr = self->freq_stream->data;
    asig_sample range = ma - mi;

    for (i = 0; i < self->base.bufsize; i++)
    {
        inc = fr[i] / self->base.sr;
        self->time += inc;

        if (self->time < 0.0)
        {
            self->time += 1.0;
        }
        else if (self->time >= 1.0)
        {
            self->time -= 1.0;
            self->value = range *uniform(self) + mi;
        }

        self->base.data[i] = self->value;
    }
}

static void kernel_generate_aia(asig_randh *self)
{
    int i;
    asig_sample inc, range;
    asig_sample *mi = self->min_stream->data;
    asig_sample ma = self->max;
    asig_sample *fr = self->freq_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        inc = fr[i] / self->base.sr;
        range = ma - mi[i];
        self->time += inc;

        if (self->time < 0.0)
        {
            self->time += 1.0;
        }
        else if (self->time >= 1.0)
        {
            self->time -= 1.0;
            self->value = range *uniform(self) + mi[i];
        }

        self->base.data[i] = self->value;
    }
}

static void kernel_generate_iaa(asig_randh *self)
{
    int i;
    asig_sample inc, range;
    asig_sample mi = self->min;
    asig_sample *ma = self->max_stream->data;
    asig_sample *fr = self->freq_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        inc = fr[i] / self->base.sr;
        range = ma[i] - mi;
        self->time += inc;

        if (self->time < 0.0)
        {
            self->time += 1.0;
        }
        else if (self->time >= 1.0)
        {
            self->time -= 1.0;
            self->value = range *uniform(self) + mi;
        }

        self->base.data[i] = self->value;
    }
}

static void kernel_generate_aaa(asig_randh *self)
{
    int i;
    asig_sample inc, range;
    asig_sample *mi = self->min_stream->data;
    asig_sample *ma = self->max_stream->data;
    asig_sample *fr = self->freq_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        inc = fr[i] / self->base.sr;
        range = ma[i] - mi[i];
        self->time += inc;

        if (self->time < 0.0)
        {
            self->time += 1.0;
        }
        else if (self->time >= 1.0)
        {
            self->time -= 1.0;
            self->value = range *uniform(self) + mi[i];
        }

        self->base.data[i] = self->value;
    }
}

static void select_process(asig_randh *self)
{
    int procmode;
    procmode = (self->min_stream != NULL) + (self->max_stream != NULL) * 10 + (self->freq_stream != NULL) * 100;

    switch (procmode)
    {
        case 0:
            self->process = kernel_generate_iii;
            break;

        case 1:
            self->process = kernel_generate_aii;
            break;

        case 10:
            self->process = kernel_generate_iai;
            break;

        case 11:
            self->process = kernel_generate_aai;
            break;

        case 100:
            self->process = kernel_generate_iia;
            break;

        case 101:
            self->process = kernel_generate_aia;
            break;

        case 110:
            self->process = kernel_generate_iaa;
            break;

        case 111:
            self->process = kernel_generate_aaa;
            break;
    }

}

static void process_callback(void *object)
{
    asig_randh_process(object);
}

asig_status asig_randh_init(
    asig_randh *self,
    double sample_rate,
    int frames,
    uint32_t *random_state,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self,0,sizeof(*self));
    asig_status status = asig_object_init(&self->base,sample_rate,frames,&selected,process_callback,self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->min = 0;
    self->max = 1;
    self->freq = 1;
    self->seed = 1;
    self->random_state = random_state;
    select_process(self);
    asig_randh_reset(self);

    return ASIG_OK;
}

asig_status asig_randh_init_from_server(
    asig_randh *self,
    const asig_server *server,
    uint32_t *random_state,
    const asig_allocator *allocator
)
{
    return asig_randh_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        random_state,
        allocator
    );
}

void asig_randh_process(asig_randh *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_randh_set_min(asig_randh *self, double value, const asig_stream *source)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value) || (source && !asig_stream_is_valid(
        source,
        self->base.bufsize
    )))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->min = value;
    self->min_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_randh_set_max(asig_randh *self, double value, const asig_stream *source)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value) || (source && !asig_stream_is_valid(
        source,
        self->base.bufsize
    )))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->max = value;
    self->max_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_randh_set_freq(asig_randh *self, double value, const asig_stream *source)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value) || (source && !asig_stream_is_valid(
        source,
        self->base.bufsize
    )))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = value;
    self->freq_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_randh_set_random_state(asig_randh *self, uint32_t *state)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->random_state = state;

    return ASIG_OK;
}

void asig_randh_reset(asig_randh *self)
{
    asig_sample minimum = self->min_stream ? self->min_stream->data[0] : (asig_sample)self->min;
    asig_sample maximum = self->max_stream ? self->max_stream->data[0] : (asig_sample)self->max;
    self->value = (minimum+maximum)*.5;
    self->time = 1;
}

void asig_randh_destroy(asig_randh *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self,0,sizeof(*self));
}
