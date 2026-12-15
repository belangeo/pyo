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

#include "eq.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Build-selected mathematical operations preserve legacy sample precision. */
#ifdef ASIG_USE_DOUBLE
#define FILTER_COS cos
#define FILTER_POW pow
#define FILTER_SIN sin
#define FILTER_SQRT sqrt
#else
#define FILTER_COS cosf
#define FILTER_POW powf
#define FILTER_SIN sinf
#define FILTER_SQRT sqrtf
#endif // ASIG_USE_DOUBLE

static void eq_compute_coeffs_peak(asig_eq *self)
{
    asig_sample alphaMul = self->alpha * self->a;
    asig_sample alphaDiv = self->alpha / self->a;

    self->b0 = 1.0 + alphaMul;
    self->b1 = self->a1 = -2.0 * self->c;
    self->b2 = 1.0 - alphaMul;
    self->a0 = 1.0 / (1.0 + alphaDiv);
    self->a2 = 1.0 - alphaDiv;
}

static void eq_compute_coeffs_lowshelf(asig_eq *self)
{
    asig_sample twoSqrtAAlpha = FILTER_SQRT(self->a * 2.0) * self->alpha;
    asig_sample AminOneC = (self->a - 1.0) * self->c;
    asig_sample AAddOneC = (self->a + 1.0) * self->c;

    self->b0 = self->a * ((self->a + 1.0) - AminOneC + twoSqrtAAlpha);
    self->b1 = 2.0 * self->a * ((self->a - 1.0) - AAddOneC);
    self->b2 = self->a * ((self->a + 1.0) - AminOneC - twoSqrtAAlpha);
    self->a0 = 1.0 / ((self->a + 1.0) + AminOneC + twoSqrtAAlpha);
    self->a1 = -2.0 * ((self->a - 1.0) + AAddOneC);
    self->a2 = (self->a + 1.0) + AminOneC - twoSqrtAAlpha;
}

static void eq_compute_coeffs_highshelf(asig_eq *self)
{
    asig_sample twoSqrtAAlpha = FILTER_SQRT(self->a * 2.0) * self->alpha;
    asig_sample AminOneC = (self->a - 1.0) * self->c;
    asig_sample AAddOneC = (self->a + 1.0) * self->c;

    self->b0 = self->a * ((self->a + 1.0) + AminOneC + twoSqrtAAlpha);
    self->b1 = -2.0 * self->a * ((self->a - 1.0) + AAddOneC);
    self->b2 = self->a * ((self->a + 1.0) + AminOneC - twoSqrtAAlpha);
    self->a0 = 1.0 / ((self->a + 1.0) - AminOneC + twoSqrtAAlpha);
    self->a1 = 2.0 * ((self->a - 1.0) - AAddOneC);
    self->a2 = (self->a + 1.0) - AminOneC - twoSqrtAAlpha;
}

static void eq_compute_variables(asig_eq *self, asig_sample freq, asig_sample q, asig_sample boost)
{
    if (freq <= 1)
    {
        freq = 1;
    }
    else if (freq >= self->nyquist)
    {
        freq = self->nyquist;
    }

    self->a = FILTER_POW(10.0, boost / 40.0);
    self->w0 = freq * self->two_pi_over_sr;
    self->c = FILTER_COS(self->w0);
    self->alpha = FILTER_SIN(self->w0) / (2 * q);
    (*self->coeffs_func_ptr)(self);
}

static void eq_filters_iii(asig_eq *self)
{
    asig_sample val;
    int i;
    const asig_sample *in = self->input->data;

    if (self->init == 1)
    {
        self->x1 = self->x2 = self->y1 = self->y2 = in[0];
        self->init = 0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        val = ( (self->b0 * in[i]) + (self->b1 * self->x1) + (self->b2 * self->x2) - (self->a1 * self->y1) - (self->a2 * self->y2) ) * self->a0;
        self->y2 = self->y1;
        self->base.data[i] = self->y1 = val;
        self->x2 = self->x1;
        self->x1 = in[i];
    }
}

static void eq_filters_aii(asig_eq *self)
{
    asig_sample val, q, boost;
    int i;
    const asig_sample *in = self->input->data;

    if (self->init == 1)
    {
        self->x1 = self->x2 = self->y1 = self->y2 = in[0];
        self->init = 0;
    }

    const asig_sample *fr = self->freq_stream->data;
    q = self->q;
    boost = self->boost;

    for (i = 0; i < self->base.bufsize; i++)
    {
        eq_compute_variables(self, fr[i], q, boost);
        val = ( (self->b0 * in[i]) + (self->b1 * self->x1) + (self->b2 * self->x2) - (self->a1 * self->y1) - (self->a2 * self->y2) ) * self->a0;
        self->y2 = self->y1;
        self->base.data[i] = self->y1 = val;
        self->x2 = self->x1;
        self->x1 = in[i];
    }
}

static void eq_filters_iai(asig_eq *self)
{
    asig_sample val, fr, boost;
    int i;
    const asig_sample *in = self->input->data;

    if (self->init == 1)
    {
        self->x1 = self->x2 = self->y1 = self->y2 = in[0];
        self->init = 0;
    }

    fr = self->freq;
    const asig_sample *q = self->q_stream->data;
    boost = self->boost;

    for (i = 0; i < self->base.bufsize; i++)
    {
        eq_compute_variables(self, fr, q[i], boost);
        val = ( (self->b0 * in[i]) + (self->b1 * self->x1) + (self->b2 * self->x2) - (self->a1 * self->y1) - (self->a2 * self->y2) ) * self->a0;
        self->y2 = self->y1;
        self->base.data[i] = self->y1 = val;
        self->x2 = self->x1;
        self->x1 = in[i];
    }
}

static void eq_filters_aai(asig_eq *self)
{
    asig_sample val, boost;
    int i;
    const asig_sample *in = self->input->data;

    if (self->init == 1)
    {
        self->x1 = self->x2 = self->y1 = self->y2 = in[0];
        self->init = 0;
    }

    const asig_sample *fr = self->freq_stream->data;
    const asig_sample *q = self->q_stream->data;
    boost = self->boost;

    for (i = 0; i < self->base.bufsize; i++)
    {
        eq_compute_variables(self, fr[i], q[i], boost);
        val = ( (self->b0 * in[i]) + (self->b1 * self->x1) + (self->b2 * self->x2) - (self->a1 * self->y1) - (self->a2 * self->y2) ) * self->a0;
        self->y2 = self->y1;
        self->base.data[i] = self->y1 = val;
        self->x2 = self->x1;
        self->x1 = in[i];
    }
}

static void eq_filters_iia(asig_eq *self)
{
    asig_sample val, fr, q;
    int i;
    const asig_sample *in = self->input->data;

    if (self->init == 1)
    {
        self->x1 = self->x2 = self->y1 = self->y2 = in[0];
        self->init = 0;
    }

    fr = self->freq;
    q = self->q;
    const asig_sample *boost = self->boost_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        eq_compute_variables(self, fr, q, boost[i]);
        val = ( (self->b0 * in[i]) + (self->b1 * self->x1) + (self->b2 * self->x2) - (self->a1 * self->y1) - (self->a2 * self->y2) ) * self->a0;
        self->y2 = self->y1;
        self->base.data[i] = self->y1 = val;
        self->x2 = self->x1;
        self->x1 = in[i];
    }
}

static void eq_filters_aia(asig_eq *self)
{
    asig_sample val, q;
    int i;
    const asig_sample *in = self->input->data;

    if (self->init == 1)
    {
        self->x1 = self->x2 = self->y1 = self->y2 = in[0];
        self->init = 0;
    }

    const asig_sample *fr = self->freq_stream->data;
    q = self->q;
    const asig_sample *boost = self->boost_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        eq_compute_variables(self, fr[i], q, boost[i]);
        val = ( (self->b0 * in[i]) + (self->b1 * self->x1) + (self->b2 * self->x2) - (self->a1 * self->y1) - (self->a2 * self->y2) ) * self->a0;
        self->y2 = self->y1;
        self->base.data[i] = self->y1 = val;
        self->x2 = self->x1;
        self->x1 = in[i];
    }
}

static void eq_filters_iaa(asig_eq *self)
{
    asig_sample val, fr;
    int i;
    const asig_sample *in = self->input->data;

    if (self->init == 1)
    {
        self->x1 = self->x2 = self->y1 = self->y2 = in[0];
        self->init = 0;
    }

    fr = self->freq;
    const asig_sample *q = self->q_stream->data;
    const asig_sample *boost = self->boost_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        eq_compute_variables(self, fr, q[i], boost[i]);
        val = ( (self->b0 * in[i]) + (self->b1 * self->x1) + (self->b2 * self->x2) - (self->a1 * self->y1) - (self->a2 * self->y2) ) * self->a0;
        self->y2 = self->y1;
        self->base.data[i] = self->y1 = val;
        self->x2 = self->x1;
        self->x1 = in[i];
    }
}

static void eq_filters_aaa(asig_eq *self)
{
    asig_sample val;
    int i;
    const asig_sample *in = self->input->data;

    if (self->init == 1)
    {
        self->x1 = self->x2 = self->y1 = self->y2 = in[0];
        self->init = 0;
    }

    const asig_sample *fr = self->freq_stream->data;
    const asig_sample *q = self->q_stream->data;
    const asig_sample *boost = self->boost_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        eq_compute_variables(self, fr[i], q[i], boost[i]);
        val = ( (self->b0 * in[i]) + (self->b1 * self->x1) + (self->b2 * self->x2) - (self->a1 * self->y1) - (self->a2 * self->y2) ) * self->a0;
        self->y2 = self->y1;
        self->base.data[i] = self->y1 = val;
        self->x2 = self->x1;
        self->x1 = in[i];
    }
}

static void eq_select_mode(asig_eq *self)
{
    int procmode;
    procmode = (self->freq_stream != NULL) + (self->q_stream != NULL) * 10 + (self->boost_stream != NULL) * 100;

    switch (self->filtertype)
    {
        case 0:
            self->coeffs_func_ptr = eq_compute_coeffs_peak;
            break;

        case 1:
            self->coeffs_func_ptr = eq_compute_coeffs_lowshelf;
            break;

        case 2:
            self->coeffs_func_ptr = eq_compute_coeffs_highshelf;
            break;
    }

    switch (procmode)
    {
        case 0:
            eq_compute_variables(self, self->freq, self->q, self->boost);
            self->process = eq_filters_iii;
            break;

        case 1:
            self->process = eq_filters_aii;
            break;

        case 10:
            self->process = eq_filters_iai;
            break;

        case 11:
            self->process = eq_filters_aai;
            break;

        case 100:
            self->process = eq_filters_iia;
            break;

        case 101:
            self->process = eq_filters_aia;
            break;

        case 110:
            self->process = eq_filters_iaa;
            break;

        case 111:
            self->process = eq_filters_aaa;
            break;
    }

}

static void process_callback(void *object)
{
    asig_eq_process(object);
}

asig_status asig_eq_init(
    asig_eq *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int filtertype,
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
        filtertype < 0 ||
        filtertype > 2)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->filtertype = 0;
    self->init = 1;
    self->nyquist = (asig_sample)self->base.sr * 0.49;
    self->two_pi_over_sr = 6.283185307179586476925286766559 / (asig_sample)self->base.sr;
    self->freq = 1000;
    self->q = 1;
    self->boost = -3.0;
    self->filtertype = filtertype;
    self->input = input;
    eq_select_mode(self);

    return ASIG_OK;
}

asig_status asig_eq_init_from_server(
    asig_eq *self,
    const asig_server *server,
    const asig_stream *input,
    int filtertype,
    const asig_allocator *allocator
)
{
    return asig_eq_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        filtertype,
        allocator
    );
}

void asig_eq_destroy(asig_eq *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_eq_process(asig_eq *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_eq_set_input(asig_eq *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_eq_set_freq(asig_eq *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = value;
    self->freq_stream = source;
    eq_select_mode(self);

    return ASIG_OK;
}

asig_status asig_eq_set_q(asig_eq *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->q = value;
    self->q_stream = source;
    eq_select_mode(self);

    return ASIG_OK;
}

asig_status asig_eq_set_boost(asig_eq *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->boost = value;
    self->boost_stream = source;
    eq_select_mode(self);

    return ASIG_OK;
}

asig_status asig_eq_set_type(asig_eq *self, int filtertype)
{
    if (!self || !self->base.data || filtertype < 0 || filtertype > 2)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->filtertype = filtertype;
    eq_select_mode(self);

    return ASIG_OK;
}
