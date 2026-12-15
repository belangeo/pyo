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

#include "allpass2.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Build-selected mathematical operations preserve legacy sample precision. */
#ifdef ASIG_USE_DOUBLE
#define FILTER_COS cos
#define FILTER_EXP exp
#else
#define FILTER_COS cosf
#define FILTER_EXP expf
#endif // ASIG_USE_DOUBLE

static void allpass2_compute_variables(asig_allpass2 *self, asig_sample freq, asig_sample bw)
{
    asig_sample radius, angle;

    if (freq <= 1)
    {
        freq = 1;
    }
    else if (freq >= self->nyquist)
    {
        freq = self->nyquist;
    }

    radius = FILTER_EXP(bw * self->minus_pi_over_sr);
    angle = freq * self->two_pi_over_sr;

    self->alpha = radius * radius;
    self->beta = -2.0 * radius * FILTER_COS(angle);
}

static void allpass2_filters_ii(asig_allpass2 *self)
{
    asig_sample val;
    int i;
    const asig_sample *in = self->input->data;

    if (self->init == 1)
    {
        self->y1 = self->y2 = in[0];
        self->init = 0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        val = in[i] + (self->y1 * -self->beta) + (self->y2 * -self->alpha);
        self->base.data[i] = (val * self->alpha) + (self->y1 * self->beta) + self->y2;
        self->y2 = self->y1;
        self->y1 = val;
    }
}

static void allpass2_filters_ai(asig_allpass2 *self)
{
    asig_sample val, bw;
    int i;
    const asig_sample *in = self->input->data;

    if (self->init == 1)
    {
        self->y1 = self->y2 = in[0];
        self->init = 0;
    }

    const asig_sample *fr = self->freq_stream->data;
    bw = self->bw;

    for (i = 0; i < self->base.bufsize; i++)
    {
        allpass2_compute_variables(self, fr[i], bw);
        val = in[i] + (self->y1 * -self->beta) + (self->y2 * -self->alpha);
        self->base.data[i] = (val * self->alpha) + (self->y1 * self->beta) + self->y2;
        self->y2 = self->y1;
        self->y1 = val;
    }
}

static void allpass2_filters_ia(asig_allpass2 *self)
{
    asig_sample val, fr;
    int i;
    const asig_sample *in = self->input->data;

    if (self->init == 1)
    {
        self->y1 = self->y2 = in[0];
        self->init = 0;
    }

    fr = self->freq;
    const asig_sample *bw = self->bw_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        allpass2_compute_variables(self, fr, bw[i]);
        val = in[i] + (self->y1 * -self->beta) + (self->y2 * -self->alpha);
        self->base.data[i] = (val * self->alpha) + (self->y1 * self->beta) + self->y2;
        self->y2 = self->y1;
        self->y1 = val;
    }
}

static void allpass2_filters_aa(asig_allpass2 *self)
{
    asig_sample val;
    int i;
    const asig_sample *in = self->input->data;

    if (self->init == 1)
    {
        self->y1 = self->y2 = in[0];
        self->init = 0;
    }

    const asig_sample *fr = self->freq_stream->data;
    const asig_sample *bw = self->bw_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        allpass2_compute_variables(self, fr[i], bw[i]);
        val = in[i] + (self->y1 * -self->beta) + (self->y2 * -self->alpha);
        self->base.data[i] = (val * self->alpha) + (self->y1 * self->beta) + self->y2;
        self->y2 = self->y1;
        self->y1 = val;
    }
}

static void allpass2_select_mode(asig_allpass2 *self)
{
    int procmode;
    procmode = (self->freq_stream != NULL) + (self->bw_stream != NULL) * 10;

    switch (procmode)
    {
        case 0:
            allpass2_compute_variables(self, self->freq, self->bw);
            self->process = allpass2_filters_ii;
            break;

        case 1:
            self->process = allpass2_filters_ai;
            break;

        case 10:
            self->process = allpass2_filters_ia;
            break;

        case 11:
            self->process = allpass2_filters_aa;
            break;
    }

}

static void process_callback(void *object)
{
    asig_allpass2_process(object);
}

asig_status asig_allpass2_init(
    asig_allpass2 *self,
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

    self->init = 1;
    self->minus_pi_over_sr = -3.1415926535897932384626433832795 / self->base.sr;
    self->two_pi_over_sr = 6.283185307179586476925286766559 / self->base.sr;
    self->nyquist = (asig_sample)self->base.sr * 0.49;
    self->freq = 1000;
    self->bw = 100;
    self->input = input;
    allpass2_select_mode(self);

    return ASIG_OK;
}

asig_status asig_allpass2_init_from_server(
    asig_allpass2 *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_allpass2_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_allpass2_destroy(asig_allpass2 *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_allpass2_process(asig_allpass2 *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_allpass2_set_input(asig_allpass2 *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_allpass2_set_freq(asig_allpass2 *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = value;
    self->freq_stream = source;
    allpass2_select_mode(self);

    return ASIG_OK;
}

asig_status asig_allpass2_set_bw(asig_allpass2 *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->bw = value;
    self->bw_stream = source;
    allpass2_select_mode(self);

    return ASIG_OK;
}

