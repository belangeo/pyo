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

#include "sum_osc.h"
#include "oscillator_internal.h"

static void sum_osc_readframes_iii(asig_sum_osc *self)
{
    asig_sample mod_freq, mod_delta, freq_delta, x, y, ind2, theta_minus_beta, sin1, sin2, cos1;
    int i, ipart;

    asig_sample freq = self->freq;
    asig_sample rat = self->ratio;
    asig_sample ind = self->index;

    freq_delta = freq * self->scale_factor;
    mod_freq = freq * rat;
    mod_delta = mod_freq * self->scale_factor;

    if (ind < 0)
    {
        ind = 0;
    }
    else if (ind > 0.999)
    {
        ind = 0.999;
    }

    ind2 = ind * ind;

    for (i = 0; i < self->base.bufsize; i++)
    {
        ipart = oscillator_int(self->theta);
        sin1 = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * (self->theta - ipart);
        theta_minus_beta = Sine_clip(self->theta - self->beta);
        ipart = oscillator_int(theta_minus_beta);
        sin2 = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * (theta_minus_beta - ipart);
        ipart = oscillator_int(self->beta);
        cos1 = COSINE_ARRAY[ipart] + (COSINE_ARRAY[ipart + 1] - COSINE_ARRAY[ipart]) * (self->beta - ipart);
        x = (sin1 - ind * sin2) / (1 + ind2 - 2 * ind * cos1);
        self->theta += freq_delta;
        self->beta += mod_delta;
        self->theta = Sine_clip(self->theta);
        self->beta = Sine_clip(self->beta);

        y = x - self->xn1 + 0.995 * self->yn1;
        self->xn1 = x;
        self->yn1 = y;

        self->base.data[i] = y * (1 - ind2);
    }
}

static void sum_osc_readframes_aii(asig_sum_osc *self)
{
    asig_sample freq, mod_freq, mod_delta, freq_delta, x, y, ind2, theta_minus_beta, sin1, sin2, cos1;
    int i, ipart;

    const asig_sample *fr = self->freq_stream->data;
    asig_sample rat = self->ratio;
    asig_sample ind = self->index;

    if (ind < 0)
    {
        ind = 0;
    }
    else if (ind > 0.999)
    {
        ind = 0.999;
    }

    ind2 = ind * ind;

    for (i = 0; i < self->base.bufsize; i++)
    {
        freq = fr[i];
        freq_delta = freq * self->scale_factor;
        mod_freq = freq * rat;
        mod_delta = mod_freq * self->scale_factor;
        ipart = oscillator_int(self->theta);
        sin1 = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * (self->theta - ipart);
        theta_minus_beta = Sine_clip(self->theta - self->beta);
        ipart = oscillator_int(theta_minus_beta);
        sin2 = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * (theta_minus_beta - ipart);
        ipart = oscillator_int(self->beta);
        cos1 = COSINE_ARRAY[ipart] + (COSINE_ARRAY[ipart + 1] - COSINE_ARRAY[ipart]) * (self->beta - ipart);
        x = (sin1 - ind * sin2) / (1 + ind2 - 2 * ind * cos1);
        self->theta += freq_delta;
        self->beta += mod_delta;
        self->theta = Sine_clip(self->theta);
        self->beta = Sine_clip(self->beta);

        y = x - self->xn1 + 0.995 * self->yn1;
        self->xn1 = x;
        self->yn1 = y;

        self->base.data[i] = y * (1 - ind2);
    }
}

static void sum_osc_readframes_iai(asig_sum_osc *self)
{
    asig_sample ratio, mod_freq, mod_delta, freq_delta, x, y, ind2, theta_minus_beta, sin1, sin2, cos1;
    int i, ipart;

    asig_sample freq = self->freq;
    const asig_sample *rat = self->ratio_stream->data;
    asig_sample ind = self->index;

    freq_delta = freq * self->scale_factor;

    if (ind < 0)
    {
        ind = 0;
    }
    else if (ind > 0.999)
    {
        ind = 0.999;
    }

    ind2 = ind * ind;

    for (i = 0; i < self->base.bufsize; i++)
    {
        ratio = rat[i];
        mod_freq = freq * ratio;
        mod_delta = mod_freq * self->scale_factor;
        ipart = oscillator_int(self->theta);
        sin1 = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * (self->theta - ipart);
        theta_minus_beta = Sine_clip(self->theta - self->beta);
        ipart = oscillator_int(theta_minus_beta);
        sin2 = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * (theta_minus_beta - ipart);
        ipart = oscillator_int(self->beta);
        cos1 = COSINE_ARRAY[ipart] + (COSINE_ARRAY[ipart + 1] - COSINE_ARRAY[ipart]) * (self->beta - ipart);
        x = (sin1 - ind * sin2) / (1 + ind2 - 2 * ind * cos1);
        self->theta += freq_delta;
        self->beta += mod_delta;
        self->theta = Sine_clip(self->theta);
        self->beta = Sine_clip(self->beta);

        y = x - self->xn1 + 0.995 * self->yn1;
        self->xn1 = x;
        self->yn1 = y;

        self->base.data[i] = y * (1 - ind2);
    }
}

static void sum_osc_readframes_aai(asig_sum_osc *self)
{
    asig_sample freq, ratio, mod_freq, mod_delta, freq_delta, x, y, ind2, theta_minus_beta, sin1, sin2, cos1;
    int i, ipart;

    const asig_sample *fr = self->freq_stream->data;
    const asig_sample *rat = self->ratio_stream->data;
    asig_sample ind = self->index;

    if (ind < 0)
    {
        ind = 0;
    }
    else if (ind > 0.999)
    {
        ind = 0.999;
    }

    ind2 = ind * ind;

    for (i = 0; i < self->base.bufsize; i++)
    {
        freq = fr[i];
        ratio = rat[i];
        freq_delta = freq * self->scale_factor;
        mod_freq = freq * ratio;
        mod_delta = mod_freq * self->scale_factor;
        ipart = oscillator_int(self->theta);
        sin1 = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * (self->theta - ipart);
        theta_minus_beta = Sine_clip(self->theta - self->beta);
        ipart = oscillator_int(theta_minus_beta);
        sin2 = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * (theta_minus_beta - ipart);
        ipart = oscillator_int(self->beta);
        cos1 = COSINE_ARRAY[ipart] + (COSINE_ARRAY[ipart + 1] - COSINE_ARRAY[ipart]) * (self->beta - ipart);
        x = (sin1 - ind * sin2) / (1 + ind2 - 2 * ind * cos1);
        self->theta += freq_delta;
        self->beta += mod_delta;
        self->theta = Sine_clip(self->theta);
        self->beta = Sine_clip(self->beta);

        y = x - self->xn1 + 0.995 * self->yn1;
        self->xn1 = x;
        self->yn1 = y;

        self->base.data[i] = y * (1 - ind2);
    }
}

static void sum_osc_readframes_iia(asig_sum_osc *self)
{
    asig_sample ind, mod_freq, mod_delta, freq_delta, x, y, ind2, theta_minus_beta, sin1, sin2, cos1;
    int i, ipart;

    asig_sample freq = self->freq;
    asig_sample rat = self->ratio;
    const asig_sample *index = self->index_stream->data;

    freq_delta = freq * self->scale_factor;
    mod_freq = freq * rat;
    mod_delta = mod_freq * self->scale_factor;

    for (i = 0; i < self->base.bufsize; i++)
    {
        ind = index[i];

        if (ind < 0)
        {
            ind = 0;
        }
        else if (ind > 0.999)
        {
            ind = 0.999;
        }

        ind2 = ind * ind;
        ipart = oscillator_int(self->theta);
        sin1 = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * (self->theta - ipart);
        theta_minus_beta = Sine_clip(self->theta - self->beta);
        ipart = oscillator_int(theta_minus_beta);
        sin2 = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * (theta_minus_beta - ipart);
        ipart = oscillator_int(self->beta);
        cos1 = COSINE_ARRAY[ipart] + (COSINE_ARRAY[ipart + 1] - COSINE_ARRAY[ipart]) * (self->beta - ipart);
        x = (sin1 - ind * sin2) / (1 + ind2 - 2 * ind * cos1);
        self->theta += freq_delta;
        self->beta += mod_delta;
        self->theta = Sine_clip(self->theta);
        self->beta = Sine_clip(self->beta);

        y = x - self->xn1 + 0.995 * self->yn1;
        self->xn1 = x;
        self->yn1 = y;

        self->base.data[i] = y * (1 - ind2);
    }
}

static void sum_osc_readframes_aia(asig_sum_osc *self)
{
    asig_sample freq, ind, mod_freq, mod_delta, freq_delta, x, y, ind2, theta_minus_beta, sin1, sin2, cos1;
    int i, ipart;

    const asig_sample *fr = self->freq_stream->data;
    asig_sample rat = self->ratio;
    const asig_sample *index = self->index_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        freq = fr[i];
        ind = index[i];
        freq_delta = freq * self->scale_factor;
        mod_freq = freq * rat;
        mod_delta = mod_freq * self->scale_factor;

        if (ind < 0)
        {
            ind = 0;
        }
        else if (ind > 0.999)
        {
            ind = 0.999;
        }

        ind2 = ind * ind;
        ipart = oscillator_int(self->theta);
        sin1 = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * (self->theta - ipart);
        theta_minus_beta = Sine_clip(self->theta - self->beta);
        ipart = oscillator_int(theta_minus_beta);
        sin2 = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * (theta_minus_beta - ipart);
        ipart = oscillator_int(self->beta);
        cos1 = COSINE_ARRAY[ipart] + (COSINE_ARRAY[ipart + 1] - COSINE_ARRAY[ipart]) * (self->beta - ipart);
        x = (sin1 - ind * sin2) / (1 + ind2 - 2 * ind * cos1);
        self->theta += freq_delta;
        self->beta += mod_delta;
        self->theta = Sine_clip(self->theta);
        self->beta = Sine_clip(self->beta);

        y = x - self->xn1 + 0.995 * self->yn1;
        self->xn1 = x;
        self->yn1 = y;

        self->base.data[i] = y * (1 - ind2);
    }
}

static void sum_osc_readframes_iaa(asig_sum_osc *self)
{
    asig_sample ratio, ind, mod_freq, mod_delta, freq_delta, x, y, ind2, theta_minus_beta, sin1, sin2, cos1;
    int i, ipart;

    asig_sample freq = self->freq;
    const asig_sample *rat = self->ratio_stream->data;
    const asig_sample *index = self->index_stream->data;

    freq_delta = freq * self->scale_factor;

    for (i = 0; i < self->base.bufsize; i++)
    {
        ind = index[i];
        ratio = rat[i];
        mod_freq = freq * ratio;
        mod_delta = mod_freq * self->scale_factor;

        if (ind < 0)
        {
            ind = 0;
        }
        else if (ind > 0.999)
        {
            ind = 0.999;
        }

        ind2 = ind * ind;
        ipart = oscillator_int(self->theta);
        sin1 = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * (self->theta - ipart);
        theta_minus_beta = Sine_clip(self->theta - self->beta);
        ipart = oscillator_int(theta_minus_beta);
        sin2 = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * (theta_minus_beta - ipart);
        ipart = oscillator_int(self->beta);
        cos1 = COSINE_ARRAY[ipart] + (COSINE_ARRAY[ipart + 1] - COSINE_ARRAY[ipart]) * (self->beta - ipart);
        x = (sin1 - ind * sin2) / (1 + ind2 - 2 * ind * cos1);
        self->theta += freq_delta;
        self->beta += mod_delta;
        self->theta = Sine_clip(self->theta);
        self->beta = Sine_clip(self->beta);

        y = x - self->xn1 + 0.995 * self->yn1;
        self->xn1 = x;
        self->yn1 = y;

        self->base.data[i] = y * (1 - ind2);
    }
}

static void sum_osc_readframes_aaa(asig_sum_osc *self)
{
    asig_sample freq, ratio, ind, mod_freq, mod_delta, freq_delta, x, y, ind2, theta_minus_beta, sin1, sin2, cos1;
    int i, ipart;

    const asig_sample *fr = self->freq_stream->data;
    const asig_sample *rat = self->ratio_stream->data;
    const asig_sample *index = self->index_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        freq = fr[i];
        ind = index[i];
        ratio = rat[i];
        freq_delta = freq * self->scale_factor;
        mod_freq = freq * ratio;
        mod_delta = mod_freq * self->scale_factor;

        if (ind < 0)
        {
            ind = 0;
        }
        else if (ind > 0.999)
        {
            ind = 0.999;
        }

        ind2 = ind * ind;
        ipart = oscillator_int(self->theta);
        sin1 = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * (self->theta - ipart);
        theta_minus_beta = Sine_clip(self->theta - self->beta);
        ipart = oscillator_int(theta_minus_beta);
        sin2 = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * (theta_minus_beta - ipart);
        ipart = oscillator_int(self->beta);
        cos1 = COSINE_ARRAY[ipart] + (COSINE_ARRAY[ipart + 1] - COSINE_ARRAY[ipart]) * (self->beta - ipart);
        x = (sin1 - ind * sin2) / (1 + ind2 - 2 * ind * cos1);
        self->theta += freq_delta;
        self->beta += mod_delta;
        self->theta = Sine_clip(self->theta);
        self->beta = Sine_clip(self->beta);

        y = x - self->xn1 + 0.995 * self->yn1;
        self->xn1 = x;
        self->yn1 = y;

        self->base.data[i] = y * (1 - ind2);
    }
}

static void select_mode(asig_sum_osc *self)
{
    if (self->freq_stream == NULL && self->ratio_stream == NULL && self->index_stream == NULL)
    {
        self->process = sum_osc_readframes_iii;
    }

    if (self->freq_stream != NULL && self->ratio_stream == NULL && self->index_stream == NULL)
    {
        self->process = sum_osc_readframes_aii;
    }

    if (self->freq_stream == NULL && self->ratio_stream != NULL && self->index_stream == NULL)
    {
        self->process = sum_osc_readframes_iai;
    }

    if (self->freq_stream != NULL && self->ratio_stream != NULL && self->index_stream == NULL)
    {
        self->process = sum_osc_readframes_aai;
    }

    if (self->freq_stream == NULL && self->ratio_stream == NULL && self->index_stream != NULL)
    {
        self->process = sum_osc_readframes_iia;
    }

    if (self->freq_stream != NULL && self->ratio_stream == NULL && self->index_stream != NULL)
    {
        self->process = sum_osc_readframes_aia;
    }

    if (self->freq_stream == NULL && self->ratio_stream != NULL && self->index_stream != NULL)
    {
        self->process = sum_osc_readframes_iaa;
    }

    if (self->freq_stream != NULL && self->ratio_stream != NULL && self->index_stream != NULL)
    {
        self->process = sum_osc_readframes_aaa;
    }

}

static void process_callback(void *object)
{
    asig_sum_osc_process(object);
}

asig_status asig_sum_osc_init(asig_sum_osc *self, double sample_rate, int frames, const asig_allocator *allocator)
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
    self->ratio = 0.5;
    self->index = 0.5;
    self->theta = self->beta = 0.;
    self->xn1 = self->yn1 = 0.0;
    self->scale_factor = 512.0 / self->base.sr;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_sum_osc_init_from_server(
    asig_sum_osc *self,
    const asig_server *server,
    const asig_allocator *allocator
)
{
    return asig_sum_osc_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_sum_osc_process(asig_sum_osc *self)
{
    self->process(self);

    self->base.postprocess(&self->base);
}

void asig_sum_osc_destroy(asig_sum_osc *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_sum_osc_set_freq(asig_sum_osc *self, double value, const asig_stream *source)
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

asig_status asig_sum_osc_set_ratio(asig_sum_osc *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->ratio = value;
    self->ratio_stream = source;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_sum_osc_set_index(asig_sum_osc *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->index = value;
    self->index_stream = source;
    select_mode(self);

    return ASIG_OK;
}
