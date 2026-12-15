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

#include "complex_res.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Build-selected mathematical operations preserve legacy sample precision. */
#ifdef ASIG_USE_DOUBLE
#define FILTER_COS cos
#define FILTER_EXP exp
#define FILTER_SIN sin
#else
#define FILTER_COS cosf
#define FILTER_EXP expf
#define FILTER_SIN sinf
#endif // ASIG_USE_DOUBLE

static void complex_res_filters_ii(asig_complex_res *self)
{
    int i;
    asig_sample ang, x, y;
    const asig_sample *in = self->input->data;
    asig_sample freq = self->freq;
    asig_sample decay = self->decay;

    if (decay <= 0.0001)
    {
        decay = 0.0001;
    }

    if (decay != self->last_decay || freq != self->last_freq)
    {
        self->res = FILTER_EXP(-1.0 / (decay * self->base.sr));
        //self->norm = (1.0-self->res*self->res)/self->res;
        self->last_decay = decay;
        ang = (freq * self->one_on_sr) * 6.283185307179586476925286766559;
        self->coeffx = self->res * FILTER_COS(ang);
        self->coeffy = self->res * FILTER_SIN(ang);
        self->last_freq = freq;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        x = self->coeffx * self->x - self->coeffy * self->y + in[i];
        y = self->coeffy * self->x + self->coeffx * self->y;
        self->base.data[i] = y * self->norm;
        self->x = x;
        self->y = y;
    }
}

static void complex_res_filters_ai(asig_complex_res *self)
{
    int i, check = 0;
    asig_sample freq, ang, x, y;
    const asig_sample *in = self->input->data;
    const asig_sample *fr = self->freq_stream->data;
    asig_sample decay = self->decay;

    if (decay <= 0.0001)
    {
        decay = 0.0001;
    }

    if (decay != self->last_decay)
    {
        self->res = FILTER_EXP(-1.0 / (decay * self->base.sr));
        //self->norm = (1.0-self->res*self->res)/self->res;
        self->last_decay = decay;
        check = 1;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        freq = fr[i];

        if (freq != self->last_freq || check)
        {
            ang = (freq * self->one_on_sr) * 6.283185307179586476925286766559;
            self->coeffx = self->res * FILTER_COS(ang);
            self->coeffy = self->res * FILTER_SIN(ang);
            self->last_freq = freq;
            check = 0;
        }

        x = self->coeffx * self->x - self->coeffy * self->y + in[i];
        y = self->coeffy * self->x + self->coeffx * self->y;
        self->base.data[i] = y * self->norm;
        self->x = x;
        self->y = y;
    }
}

static void complex_res_filters_ia(asig_complex_res *self)
{
    int i;
    asig_sample decay, ang, x, y;
    const asig_sample *in = self->input->data;
    asig_sample freq = self->freq;
    const asig_sample *dec = self->decay_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        decay = dec[i];

        if (decay <= 0.0001)
        {
            decay = 0.0001;
        }

        if (freq != self->last_freq || decay != self->last_decay)
        {
            self->res = FILTER_EXP(-1.0 / (decay * self->base.sr));
            //self->norm = (1.0-self->res*self->res)/self->res;
            self->last_decay = decay;
            ang = (freq * self->one_on_sr) * 6.283185307179586476925286766559;
            self->coeffx = self->res * FILTER_COS(ang);
            self->coeffy = self->res * FILTER_SIN(ang);
            self->last_freq = freq;
        }

        x = self->coeffx * self->x - self->coeffy * self->y + in[i];
        y = self->coeffy * self->x + self->coeffx * self->y;
        self->base.data[i] = y * self->norm;
        self->x = x;
        self->y = y;
    }
}

static void complex_res_filters_aa(asig_complex_res *self)
{
    int i;
    asig_sample freq, decay, ang, x, y;
    const asig_sample *in = self->input->data;
    const asig_sample *fr = self->freq_stream->data;
    const asig_sample *dec = self->decay_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        freq = fr[i];
        decay = dec[i];

        if (decay <= 0.0001)
        {
            decay = 0.0001;
        }

        if (freq != self->last_freq || decay != self->last_decay)
        {
            self->res = FILTER_EXP(-1.0 / (decay * self->base.sr));
            //self->norm = (1.0-self->res*self->res)/self->res;
            self->last_decay = decay;
            ang = (freq * self->one_on_sr) * 6.283185307179586476925286766559;
            self->coeffx = self->res * FILTER_COS(ang);
            self->coeffy = self->res * FILTER_SIN(ang);
            self->last_freq = freq;
        }

        x = self->coeffx * self->x - self->coeffy * self->y + in[i];
        y = self->coeffy * self->x + self->coeffx * self->y;
        self->base.data[i] = y * self->norm;
        self->x = x;
        self->y = y;
    }
}

static void complex_res_select_mode(asig_complex_res *self)
{
    int procmode;
    procmode = (self->freq_stream != NULL) + (self->decay_stream != NULL) * 10;

    switch (procmode)
    {
        case 0:
            self->process = complex_res_filters_ii;
            break;

        case 1:
            self->process = complex_res_filters_ai;
            break;

        case 10:
            self->process = complex_res_filters_ia;
            break;

        case 11:
            self->process = complex_res_filters_aa;
            break;
    }

}

static void process_callback(void *object)
{
    asig_complex_res_process(object);
}

asig_status asig_complex_res_init(
    asig_complex_res *self,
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

    self->last_freq = self->last_decay = -1.0;
    self->x = self->y = 0.0;
    self->res = 1.0;
    self->norm = 0.01; /* normalization factor fixed at -40 dB */
    self->coeffx = self->coeffy = 0.0;
    self->one_on_sr = 1.0 / self->base.sr;
    self->freq = 1000;
    self->decay = .25;
    self->input = input;
    complex_res_select_mode(self);

    return ASIG_OK;
}

asig_status asig_complex_res_init_from_server(
    asig_complex_res *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_complex_res_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_complex_res_destroy(asig_complex_res *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_complex_res_process(asig_complex_res *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_complex_res_set_input(asig_complex_res *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_complex_res_set_freq(asig_complex_res *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = value;
    self->freq_stream = source;
    complex_res_select_mode(self);

    return ASIG_OK;
}

asig_status asig_complex_res_set_decay(asig_complex_res *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->decay = value;
    self->decay_stream = source;
    complex_res_select_mode(self);

    return ASIG_OK;
}

