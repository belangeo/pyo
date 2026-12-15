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

#include "moog_lp.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Build-selected mathematical operations preserve legacy sample precision. */
#ifdef ASIG_USE_DOUBLE
#define FILTER_SIN sin
#else
#define FILTER_SIN sinf
#endif // ASIG_USE_DOUBLE

static void moog_lp_compute_coeffs(asig_moog_lp *self, asig_sample freq, asig_sample res)
{
    asig_sample f, fi, t, t2;

    if (freq < 0.1)
    {
        freq = 0.1;
    }
    else if (freq > self->nyquist)
    {
        freq = self->nyquist;
    }

    if (res < 0.0)
    {
        res = 0.0;
    }
    else if (res > 10.0)
    {
        res = 10.0;
    }

    f = (freq + freq) * self->one_over_sr;
    fi = 1.0 - f;
    self->p = f * (1.8 - 0.8 * f);
    self->k = 2.0 * FILTER_SIN(f * 3.1415926535897932384626433832795 * 0.5) - 1.0;
    t = (1.0 - self->p) * 1.386249;
    t2 = 12.0 + t * t;
    self->r = res * 0.5 * (t2 + 6.0 * t) / (t2 - 6.0 * t);
    /* Resonance compensation according to normalized frequency. */
    self->r *= fi * fi * fi * 0.9 + 0.1;
}

static void moog_lp_filters_ii(asig_moog_lp *self)
{
    asig_sample x, fr, res;
    int i;
    const asig_sample *in = self->input->data;
    fr = self->freq;
    res = self->res;

    if (fr != self->last_freq || res != self->last_res)
    {
        self->last_freq = fr;
        self->last_res = res;
        moog_lp_compute_coeffs(self, fr, res);
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        x = in[i] - self->r * self->y4;
        self->y1 = (x + self->old_x) * self->p - self->k * self->y1;
        self->y2 = (self->y1 + self->old_y1) * self->p - self->k * self->y2;
        self->y3 = (self->y2 + self->old_y2) * self->p - self->k * self->y3;
        self->y4 = (self->y3 + self->old_y3) * self->p - self->k * self->y4;
        self->y4 -= (self->y4 * self->y4 * self->y4) * 0.16666666666666666;
        self->old_x = x;
        self->old_y1 = self->y1;
        self->old_y2 = self->y2;
        self->old_y3 = self->y3;
        self->base.data[i] = self->y4;
    }
}

static void moog_lp_filters_ai(asig_moog_lp *self)
{
    asig_sample x, fr, res;
    int i;
    const asig_sample *in = self->input->data;
    const asig_sample *freq = self->freq_stream->data;
    res = self->res;

    for (i = 0; i < self->base.bufsize; i++)
    {
        fr = freq[i];

        if (fr != self->last_freq || res != self->last_res)
        {
            self->last_freq = fr;
            self->last_res = res;
            moog_lp_compute_coeffs(self, fr, res);
        }

        x = in[i] - self->r * self->y4;
        self->y1 = (x + self->old_x) * self->p - self->k * self->y1;
        self->y2 = (self->y1 + self->old_y1) * self->p - self->k * self->y2;
        self->y3 = (self->y2 + self->old_y2) * self->p - self->k * self->y3;
        self->y4 = (self->y3 + self->old_y3) * self->p - self->k * self->y4;
        self->y4 -= (self->y4 * self->y4 * self->y4) * 0.16666666666666666;
        self->old_x = x;
        self->old_y1 = self->y1;
        self->old_y2 = self->y2;
        self->old_y3 = self->y3;
        self->base.data[i] = self->y4;
    }
}

static void moog_lp_filters_ia(asig_moog_lp *self)
{
    asig_sample x, fr, res;
    int i;
    const asig_sample *in = self->input->data;
    fr = self->freq;
    const asig_sample *rz = self->res_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        res = rz[i];

        if (fr != self->last_freq || res != self->last_res)
        {
            self->last_freq = fr;
            self->last_res = res;
            moog_lp_compute_coeffs(self, fr, res);
        }

        x = in[i] - self->r * self->y4;
        self->y1 = (x + self->old_x) * self->p - self->k * self->y1;
        self->y2 = (self->y1 + self->old_y1) * self->p - self->k * self->y2;
        self->y3 = (self->y2 + self->old_y2) * self->p - self->k * self->y3;
        self->y4 = (self->y3 + self->old_y3) * self->p - self->k * self->y4;
        self->y4 -= (self->y4 * self->y4 * self->y4) * 0.16666666666666666;
        self->old_x = x;
        self->old_y1 = self->y1;
        self->old_y2 = self->y2;
        self->old_y3 = self->y3;
        self->base.data[i] = self->y4;
    }
}

static void moog_lp_filters_aa(asig_moog_lp *self)
{
    asig_sample x, fr, res;
    int i;
    const asig_sample *in = self->input->data;
    const asig_sample *freq = self->freq_stream->data;
    const asig_sample *rz = self->res_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        fr = freq[i];
        res = rz[i];

        if (fr != self->last_freq || res != self->last_res)
        {
            self->last_freq = fr;
            self->last_res = res;
            moog_lp_compute_coeffs(self, fr, res);
        }

        x = in[i] - self->r * self->y4;
        self->y1 = (x + self->old_x) * self->p - self->k * self->y1;
        self->y2 = (self->y1 + self->old_y1) * self->p - self->k * self->y2;
        self->y3 = (self->y2 + self->old_y2) * self->p - self->k * self->y3;
        self->y4 = (self->y3 + self->old_y3) * self->p - self->k * self->y4;
        self->y4 -= (self->y4 * self->y4 * self->y4) * 0.16666666666666666;
        self->old_x = x;
        self->old_y1 = self->y1;
        self->old_y2 = self->y2;
        self->old_y3 = self->y3;
        self->base.data[i] = self->y4;
    }
}

static void moog_lp_select_mode(asig_moog_lp *self)
{
    int procmode;
    procmode = (self->freq_stream != NULL) + (self->res_stream != NULL) * 10;

    switch (procmode)
    {
        case 0:
            self->process = moog_lp_filters_ii;
            break;

        case 1:
            self->process = moog_lp_filters_ai;
            break;

        case 10:
            self->process = moog_lp_filters_ia;
            break;

        case 11:
            self->process = moog_lp_filters_aa;
            break;
    }

}

static void process_callback(void *object)
{
    asig_moog_lp_process(object);
}

asig_status asig_moog_lp_init(
    asig_moog_lp *self,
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

    self->last_freq = self->last_res = -1.0;
    self->y1 = self->y2 = self->y3 = self->y4 = self->old_x = self->old_y1 = self->old_y2 = self->old_y3 - 0.0;
    self->nyquist = (asig_sample)self->base.sr * 0.49;
    self->one_over_sr = 1.0 / (asig_sample)self->base.sr;
    self->freq = 1000;
    self->res = 1;
    self->input = input;
    moog_lp_select_mode(self);

    return ASIG_OK;
}

asig_status asig_moog_lp_init_from_server(
    asig_moog_lp *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_moog_lp_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_moog_lp_destroy(asig_moog_lp *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_moog_lp_process(asig_moog_lp *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_moog_lp_set_input(asig_moog_lp *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_moog_lp_set_freq(asig_moog_lp *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = value;
    self->freq_stream = source;
    moog_lp_select_mode(self);

    return ASIG_OK;
}

asig_status asig_moog_lp_set_res(asig_moog_lp *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->res = value;
    self->res_stream = source;
    moog_lp_select_mode(self);

    return ASIG_OK;
}

