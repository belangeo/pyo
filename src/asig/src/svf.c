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

#include "svf.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Build-selected mathematical operations preserve legacy sample precision. */
#ifdef ASIG_USE_DOUBLE
#define FILTER_SIN sin
#else
#define FILTER_SIN sinf
#endif // ASIG_USE_DOUBLE

static void svf_filters_iii(asig_svf *self)
{
    int i;
    asig_sample val, freq, q, type, q1, low, high, band, lowgain, highgain, bandgain;
    const asig_sample *in = self->input->data;
    freq = self->freq;
    q = self->q;
    type = self->type;

    if (freq < 0.1)
    {
        freq = 0.1;
    }
    else if (freq > self->sr_over_six)
    {
        freq = self->sr_over_six;
    }

    if (freq != self->last_freq)
    {
        self->last_freq = freq;
        self->w = 2.0 * FILTER_SIN(freq * self->pi_over_sr);
    }

    if (q < 0.5)
    {
        q = 0.5;
    }

    q1 = 1.0 / q;

    if (type < 0.0)
    {
        type = 0.0;
    }
    else if (type > 1.0)
    {
        type = 1.0;
    }

    lowgain = (type <= 0.5) ? (0.5 - type) : 0.0;
    highgain = (type >= 0.5) ? (type - 0.5) : 0.0;
    bandgain = (type <= 0.5) ? type : (1.0 - type);

    for (i = 0; i < self->base.bufsize; i++)
    {
        low = self->y2 + self->w * self->y1;
        high = in[i] - low - q1 * self->y1;
        band = self->w * high + self->y1;
        self->y1 = band;
        self->y2 = low;
        val = low * lowgain + high * highgain + band * bandgain;
        low = self->y4 + self->w * self->y3;
        high = val - low - q1 * self->y3;
        band = self->w * high + self->y3;
        self->y3 = band;
        self->y4 = low;
        self->base.data[i] = low * lowgain + high * highgain + band * bandgain;
    }
}

static void svf_filters_aii(asig_svf *self)
{
    int i;
    asig_sample val, freq, q, type, q1, low, high, band, lowgain, highgain, bandgain;
    const asig_sample *in = self->input->data;
    const asig_sample *fr = self->freq_stream->data;
    q = self->q;
    type = self->type;

    if (q < 0.5)
    {
        q = 0.5;
    }

    q1 = 1.0 / q;

    if (type < 0.0)
    {
        type = 0.0;
    }
    else if (type > 1.0)
    {
        type = 1.0;
    }

    lowgain = (type <= 0.5) ? (0.5 - type) : 0.0;
    highgain = (type >= 0.5) ? (type - 0.5) : 0.0;
    bandgain = (type <= 0.5) ? type : (1.0 - type);

    for (i = 0; i < self->base.bufsize; i++)
    {
        freq = fr[i];

        if (freq < 0.1)
        {
            freq = 0.1;
        }
        else if (freq > self->sr_over_six)
        {
            freq = self->sr_over_six;
        }

        if (freq != self->last_freq)
        {
            self->last_freq = freq;
            self->w = 2.0 * FILTER_SIN(freq * self->pi_over_sr);
        }

        low = self->y2 + self->w * self->y1;
        high = in[i] - low - q1 * self->y1;
        band = self->w * high + self->y1;
        self->y1 = band;
        self->y2 = low;
        val = low * lowgain + high * highgain + band * bandgain;
        low = self->y4 + self->w * self->y3;
        high = val - low - q1 * self->y3;
        band = self->w * high + self->y3;
        self->y3 = band;
        self->y4 = low;
        self->base.data[i] = low * lowgain + high * highgain + band * bandgain;
    }
}

static void svf_filters_iai(asig_svf *self)
{
    int i;
    asig_sample val, freq, q, type, q1, low, high, band, lowgain, highgain, bandgain;
    const asig_sample *in = self->input->data;
    freq = self->freq;
    const asig_sample *qst = self->q_stream->data;
    type = self->type;

    if (freq < 0.1)
    {
        freq = 0.1;
    }
    else if (freq > self->sr_over_six)
    {
        freq = self->sr_over_six;
    }

    if (freq != self->last_freq)
    {
        self->last_freq = freq;
        self->w = 2.0 * FILTER_SIN(freq * self->pi_over_sr);
    }

    if (type < 0.0)
    {
        type = 0.0;
    }
    else if (type > 1.0)
    {
        type = 1.0;
    }

    lowgain = (type <= 0.5) ? (0.5 - type) : 0.0;
    highgain = (type >= 0.5) ? (type - 0.5) : 0.0;
    bandgain = (type <= 0.5) ? type : (1.0 - type);

    for (i = 0; i < self->base.bufsize; i++)
    {
        q = qst[i];

        if (q < 0.5)
        {
            q = 0.5;
        }

        q1 = 1.0 / q;
        low = self->y2 + self->w * self->y1;
        high = in[i] - low - q1 * self->y1;
        band = self->w * high + self->y1;
        self->y1 = band;
        self->y2 = low;
        val = low * lowgain + high * highgain + band * bandgain;
        low = self->y4 + self->w * self->y3;
        high = val - low - q1 * self->y3;
        band = self->w * high + self->y3;
        self->y3 = band;
        self->y4 = low;
        self->base.data[i] = low * lowgain + high * highgain + band * bandgain;
    }
}

static void svf_filters_aai(asig_svf *self)
{
    int i;
    asig_sample val, freq, q, type, q1, low, high, band, lowgain, highgain, bandgain;
    const asig_sample *in = self->input->data;
    const asig_sample *fr = self->freq_stream->data;
    const asig_sample *qst = self->q_stream->data;
    type = self->type;

    if (type < 0.0)
    {
        type = 0.0;
    }
    else if (type > 1.0)
    {
        type = 1.0;
    }

    lowgain = (type <= 0.5) ? (0.5 - type) : 0.0;
    highgain = (type >= 0.5) ? (type - 0.5) : 0.0;
    bandgain = (type <= 0.5) ? type : (1.0 - type);

    for (i = 0; i < self->base.bufsize; i++)
    {
        freq = fr[i];
        q = qst[i];

        if (freq < 0.1)
        {
            freq = 0.1;
        }
        else if (freq > self->sr_over_six)
        {
            freq = self->sr_over_six;
        }

        if (freq != self->last_freq)
        {
            self->last_freq = freq;
            self->w = 2.0 * FILTER_SIN(freq * self->pi_over_sr);
        }

        if (q < 0.5)
        {
            q = 0.5;
        }

        q1 = 1.0 / q;
        low = self->y2 + self->w * self->y1;
        high = in[i] - low - q1 * self->y1;
        band = self->w * high + self->y1;
        self->y1 = band;
        self->y2 = low;
        val = low * lowgain + high * highgain + band * bandgain;
        low = self->y4 + self->w * self->y3;
        high = val - low - q1 * self->y3;
        band = self->w * high + self->y3;
        self->y3 = band;
        self->y4 = low;
        self->base.data[i] = low * lowgain + high * highgain + band * bandgain;
    }
}

static void svf_filters_iia(asig_svf *self)
{
    int i;
    asig_sample val, freq, q, type, q1, low, high, band, lowgain, highgain, bandgain;
    const asig_sample *in = self->input->data;
    freq = self->freq;
    q = self->q;
    const asig_sample *tp = self->type_stream->data;

    if (freq < 0.1)
    {
        freq = 0.1;
    }
    else if (freq > self->sr_over_six)
    {
        freq = self->sr_over_six;
    }

    if (freq != self->last_freq)
    {
        self->last_freq = freq;
        self->w = 2.0 * FILTER_SIN(freq * self->pi_over_sr);
    }

    if (q < 0.5)
    {
        q = 0.5;
    }

    q1 = 1.0 / q;

    for (i = 0; i < self->base.bufsize; i++)
    {
        type = tp[i];

        if (type < 0.0)
        {
            type = 0.0;
        }
        else if (type > 1.0)
        {
            type = 1.0;
        }

        lowgain = (type <= 0.5) ? (0.5 - type) : 0.0;
        highgain = (type >= 0.5) ? (type - 0.5) : 0.0;
        bandgain = (type <= 0.5) ? type : (1.0 - type);
        low = self->y2 + self->w * self->y1;
        high = in[i] - low - q1 * self->y1;
        band = self->w * high + self->y1;
        self->y1 = band;
        self->y2 = low;
        val = low * lowgain + high * highgain + band * bandgain;
        low = self->y4 + self->w * self->y3;
        high = val - low - q1 * self->y3;
        band = self->w * high + self->y3;
        self->y3 = band;
        self->y4 = low;
        self->base.data[i] = low * lowgain + high * highgain + band * bandgain;
    }
}

static void svf_filters_aia(asig_svf *self)
{
    int i;
    asig_sample val, freq, q, type, q1, low, high, band, lowgain, highgain, bandgain;
    const asig_sample *in = self->input->data;
    const asig_sample *fr = self->freq_stream->data;
    q = self->q;
    const asig_sample *tp = self->type_stream->data;

    if (q < 0.5)
    {
        q = 0.5;
    }

    q1 = 1.0 / q;

    for (i = 0; i < self->base.bufsize; i++)
    {
        freq = fr[i];
        type = tp[i];

        if (freq < 0.1)
        {
            freq = 0.1;
        }
        else if (freq > self->sr_over_six)
        {
            freq = self->sr_over_six;
        }

        if (freq != self->last_freq)
        {
            self->last_freq = freq;
            self->w = 2.0 * FILTER_SIN(freq * self->pi_over_sr);
        }

        if (type < 0.0)
        {
            type = 0.0;
        }
        else if (type > 1.0)
        {
            type = 1.0;
        }

        lowgain = (type <= 0.5) ? (0.5 - type) : 0.0;
        highgain = (type >= 0.5) ? (type - 0.5) : 0.0;
        bandgain = (type <= 0.5) ? type : (1.0 - type);
        low = self->y2 + self->w * self->y1;
        high = in[i] - low - q1 * self->y1;
        band = self->w * high + self->y1;
        self->y1 = band;
        self->y2 = low;
        val = low * lowgain + high * highgain + band * bandgain;
        low = self->y4 + self->w * self->y3;
        high = val - low - q1 * self->y3;
        band = self->w * high + self->y3;
        self->y3 = band;
        self->y4 = low;
        self->base.data[i] = low * lowgain + high * highgain + band * bandgain;
    }
}

static void svf_filters_iaa(asig_svf *self)
{
    int i;
    asig_sample val, freq, q, type, q1, low, high, band, lowgain, highgain, bandgain;
    const asig_sample *in = self->input->data;
    freq = self->freq;
    const asig_sample *qst = self->q_stream->data;
    const asig_sample *tp = self->type_stream->data;

    if (freq < 0.1)
    {
        freq = 0.1;
    }
    else if (freq > self->sr_over_six)
    {
        freq = self->sr_over_six;
    }

    if (freq != self->last_freq)
    {
        self->last_freq = freq;
        self->w = 2.0 * FILTER_SIN(freq * self->pi_over_sr);
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        q = qst[i];
        type = tp[i];

        if (q < 0.5)
        {
            q = 0.5;
        }

        q1 = 1.0 / q;

        if (type < 0.0)
        {
            type = 0.0;
        }
        else if (type > 1.0)
        {
            type = 1.0;
        }

        lowgain = (type <= 0.5) ? (0.5 - type) : 0.0;
        highgain = (type >= 0.5) ? (type - 0.5) : 0.0;
        bandgain = (type <= 0.5) ? type : (1.0 - type);
        low = self->y2 + self->w * self->y1;
        high = in[i] - low - q1 * self->y1;
        band = self->w * high + self->y1;
        self->y1 = band;
        self->y2 = low;
        val = low * lowgain + high * highgain + band * bandgain;
        low = self->y4 + self->w * self->y3;
        high = val - low - q1 * self->y3;
        band = self->w * high + self->y3;
        self->y3 = band;
        self->y4 = low;
        self->base.data[i] = low * lowgain + high * highgain + band * bandgain;
    }
}

static void svf_filters_aaa(asig_svf *self)
{
    int i;
    asig_sample val, freq, q, type, q1, low, high, band, lowgain, highgain, bandgain;
    const asig_sample *in = self->input->data;
    const asig_sample *fr = self->freq_stream->data;
    const asig_sample *qst = self->q_stream->data;
    const asig_sample *tp = self->type_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        freq = fr[i];
        q = qst[i];
        type = tp[i];

        if (freq < 0.1)
        {
            freq = 0.1;
        }
        else if (freq > self->sr_over_six)
        {
            freq = self->sr_over_six;
        }

        if (freq != self->last_freq)
        {
            self->last_freq = freq;
            self->w = 2.0 * FILTER_SIN(freq * self->pi_over_sr);
        }

        if (q < 0.5)
        {
            q = 0.5;
        }

        q1 = 1.0 / q;

        if (type < 0.0)
        {
            type = 0.0;
        }
        else if (type > 1.0)
        {
            type = 1.0;
        }

        lowgain = (type <= 0.5) ? (0.5 - type) : 0.0;
        highgain = (type >= 0.5) ? (type - 0.5) : 0.0;
        bandgain = (type <= 0.5) ? type : (1.0 - type);
        low = self->y2 + self->w * self->y1;
        high = in[i] - low - q1 * self->y1;
        band = self->w * high + self->y1;
        self->y1 = band;
        self->y2 = low;
        val = low * lowgain + high * highgain + band * bandgain;
        low = self->y4 + self->w * self->y3;
        high = val - low - q1 * self->y3;
        band = self->w * high + self->y3;
        self->y3 = band;
        self->y4 = low;
        self->base.data[i] = low * lowgain + high * highgain + band * bandgain;
    }
}

static void svf_select_mode(asig_svf *self)
{
    int procmode;
    procmode = (self->freq_stream != NULL) + (self->q_stream != NULL) * 10 + (self->type_stream != NULL) * 100;

    switch (procmode)
    {
        case 0:
            self->process = svf_filters_iii;
            break;

        case 1:
            self->process = svf_filters_aii;
            break;

        case 10:
            self->process = svf_filters_iai;
            break;

        case 11:
            self->process = svf_filters_aai;
            break;

        case 100:
            self->process = svf_filters_iia;
            break;

        case 101:
            self->process = svf_filters_aia;
            break;

        case 110:
            self->process = svf_filters_iaa;
            break;

        case 111:
            self->process = svf_filters_aaa;
            break;
    }

}

static void process_callback(void *object)
{
    asig_svf_process(object);
}

asig_status asig_svf_init(
    asig_svf *self,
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

    self->y1 = self->y2 = self->y3 = self->y4 = self->w = 0.0;
    self->last_freq = -1.0;
    self->sr_over_six = (asig_sample)self->base.sr / 6.0;
    self->pi_over_sr = 3.1415926535897932384626433832795 / self->base.sr;
    self->freq = 1000;
    self->q = 1;
    self->type = 0;
    self->input = input;
    svf_select_mode(self);

    return ASIG_OK;
}

asig_status asig_svf_init_from_server(
    asig_svf *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_svf_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_svf_destroy(asig_svf *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_svf_process(asig_svf *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_svf_set_input(asig_svf *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_svf_set_freq(asig_svf *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = value;
    self->freq_stream = source;
    svf_select_mode(self);

    return ASIG_OK;
}

asig_status asig_svf_set_q(asig_svf *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->q = value;
    self->q_stream = source;
    svf_select_mode(self);

    return ASIG_OK;
}

asig_status asig_svf_set_type(asig_svf *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->type = value;
    self->type_stream = source;
    svf_select_mode(self);

    return ASIG_OK;
}

