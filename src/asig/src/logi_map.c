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

#include "logi_map.h"
#include "random_internal.h"

static void kernel_generate_ii(asig_logi_map *self)
{
    int i;
    asig_sample inc;
    asig_sample ch = self->chaos;
    asig_sample fr = self->freq;
    inc = fr / self->base.sr;

    if (ch <= 0.0)
    {
        ch = 0.001;
    }
    else if (ch >= 1.0)
    {
        ch = 0.999;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->time += inc;

        if (self->time >= 1.0)
        {
            self->time -= 1.0;
            self->value = (ch + 3) * self->value * (1.0 - self->value);
        }

        self->base.data[i] = self->value;
    }
}

static void kernel_generate_ai(asig_logi_map *self)
{
    int i;
    asig_sample inc, ch = 0.0;
    asig_sample *chaos = self->chaos_stream->data;
    asig_sample fr = self->freq;
    inc = fr / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->time += inc;

        if (self->time >= 1.0)
        {
            self->time -= 1.0;
            ch = chaos[i];

            if (ch <= 0.0)
            {
                ch = 0.001;
            }
            else if (ch >= 1.0)
            {
                ch = 0.999;
            }

            self->value = (ch + 3) * self->value * (1.0 - self->value);
        }

        self->base.data[i] = self->value;
    }
}

static void kernel_generate_ia(asig_logi_map *self)
{
    int i;
    asig_sample inc;
    asig_sample ch = self->chaos;
    asig_sample *fr = self->freq_stream->data;

    if (ch <= 0.0)
    {
        ch = 0.001;
    }
    else if (ch >= 1.0)
    {
        ch = 0.999;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        inc = fr[i] / self->base.sr;
        self->time += inc;

        if (self->time >= 1.0)
        {
            self->time -= 1.0;
            self->value = (ch + 3) * self->value * (1.0 - self->value);
        }

        self->base.data[i] = self->value;
    }
}

static void kernel_generate_aa(asig_logi_map *self)
{
    int i;
    asig_sample inc, ch = 0.0;
    asig_sample *chaos = self->chaos_stream->data;
    asig_sample *fr = self->freq_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        inc = fr[i] / self->base.sr;
        self->time += inc;

        if (self->time >= 1.0)
        {
            self->time -= 1.0;
            ch = chaos[i];

            if (ch <= 0.0)
            {
                ch = 0.001;
            }
            else if (ch >= 1.0)
            {
                ch = 0.999;
            }

            self->value = (ch + 3) * self->value * (1.0 - self->value);
        }

        self->base.data[i] = self->value;
    }
}

static void select_process(asig_logi_map *self)
{
    int procmode;
    procmode = (self->chaos_stream != NULL) + (self->freq_stream != NULL) * 10;

    switch (procmode)
    {
        case 0:
            self->process = kernel_generate_ii;
            break;

        case 1:
            self->process = kernel_generate_ai;
            break;

        case 10:
            self->process = kernel_generate_ia;
            break;

        case 11:
            self->process = kernel_generate_aa;
            break;
    }

}

static void process_callback(void *object)
{
    asig_logi_map_process(object);
}

asig_status asig_logi_map_init(
    asig_logi_map *self,
    double sample_rate,
    int frames,
    double initial,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self,0,sizeof(*self));
    if (!isfinite(initial) || !isfinite((asig_sample)initial))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base,sample_rate,frames,&selected,process_callback,self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->chaos = 0.6;
    self->freq = 1;
    asig_sample converted = (asig_sample)initial;
    self->init = converted <= 0 ? .001 : converted >= 1 ? .999 : converted;
    select_process(self);
    self->time = 1;
    asig_logi_map_reset(self);

    return ASIG_OK;
}

asig_status asig_logi_map_init_from_server(
    asig_logi_map *self,
    const asig_server *server,
    double initial,
    const asig_allocator *allocator
)
{
    return asig_logi_map_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        initial,
        allocator
    );
}

void asig_logi_map_process(asig_logi_map *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_logi_map_set_chaos(asig_logi_map *self, double value, const asig_stream *source)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value) || (source && !asig_stream_is_valid(
        source,
        self->base.bufsize
    )))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->chaos = value;
    self->chaos_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_logi_map_set_freq(asig_logi_map *self, double value, const asig_stream *source)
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

void asig_logi_map_reset(asig_logi_map *self)
{
    self->value = self->init;
    /* Reset the map value while preserving its polling phase. */
}

void asig_logi_map_destroy(asig_logi_map *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self,0,sizeof(*self));
}
