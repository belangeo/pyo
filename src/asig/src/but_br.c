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

#include "but_br.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Build-selected mathematical operations preserve legacy sample precision. */
#ifdef ASIG_USE_DOUBLE
#define FILTER_COS cos
#define FILTER_TAN tan
#else
#define FILTER_COS cosf
#define FILTER_TAN tanf
#endif // ASIG_USE_DOUBLE

static void but_br_compute_coeffs(asig_but_br *self, asig_sample freq, asig_sample q)
{
    asig_sample bw, c, d;

    if (freq < 1.0)
    {
        freq = 1.0;
    }
    else if (freq > self->nyquist)
    {
        freq = self->nyquist;
    }

    if (q < 1.0)
    {
        q = 1.0;
    }

    bw = freq / q;
    c = FILTER_TAN(self->pi_on_sr * bw);
    d = 2.0 * FILTER_COS(2.0 * self->pi_on_sr * freq);

    self->a0 = self->a2 = 1.0 / (1.0 + c);
    self->a1 = self->b1 = -self->a0 * d;
    self->b2 = self->a0 * (1.0 - c);
}

static void but_br_filters_ii(asig_but_br *self)
{
    asig_sample val, fr, q;
    int i;
    const asig_sample *in = self->input->data;
    fr = self->freq;
    q = self->q;

    if (fr != self->last_freq || q != self->last_q)
    {
        self->last_freq = fr;
        self->last_q = q;
        but_br_compute_coeffs(self, fr, q);
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        val = self->a0 * in[i] + self->a1 * self->x1 + self->a2 * self->x2 - self->b1 * self->y1 - self->b2 * self->y2;
        self->x2 = self->x1;
        self->x1 = in[i];
        self->y2 = self->y1;
        self->base.data[i] = self->y1 = val;
    }
}

static void but_br_filters_ai(asig_but_br *self)
{
    asig_sample val, fr, q;
    int i;
    const asig_sample *in = self->input->data;
    const asig_sample *freq = self->freq_stream->data;
    q = self->q;

    for (i = 0; i < self->base.bufsize; i++)
    {
        fr = freq[i];

        if (fr != self->last_freq || q != self->last_q)
        {
            self->last_freq = fr;
            self->last_q = q;
            but_br_compute_coeffs(self, fr, q);
        }

        val = self->a0 * in[i] + self->a1 * self->x1 + self->a2 * self->x2 - self->b1 * self->y1 - self->b2 * self->y2;
        self->x2 = self->x1;
        self->x1 = in[i];
        self->y2 = self->y1;
        self->base.data[i] = self->y1 = val;
    }
}

static void but_br_filters_ia(asig_but_br *self)
{
    asig_sample val, fr, q;
    int i;
    const asig_sample *in = self->input->data;
    fr = self->freq;
    const asig_sample *qst = self->q_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        q = qst[i];

        if (fr != self->last_freq || q != self->last_q)
        {
            self->last_freq = fr;
            self->last_q = q;
            but_br_compute_coeffs(self, fr, q);
        }

        val = self->a0 * in[i] + self->a1 * self->x1 + self->a2 * self->x2 - self->b1 * self->y1 - self->b2 * self->y2;
        self->x2 = self->x1;
        self->x1 = in[i];
        self->y2 = self->y1;
        self->base.data[i] = self->y1 = val;
    }
}

static void but_br_filters_aa(asig_but_br *self)
{
    asig_sample val, fr, q;
    int i;
    const asig_sample *in = self->input->data;
    const asig_sample *freq = self->freq_stream->data;
    const asig_sample *qst = self->q_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        fr = freq[i];
        q = qst[i];

        if (fr != self->last_freq || q != self->last_q)
        {
            self->last_freq = fr;
            self->last_q = q;
            but_br_compute_coeffs(self, fr, q);
        }

        val = self->a0 * in[i] + self->a1 * self->x1 + self->a2 * self->x2 - self->b1 * self->y1 - self->b2 * self->y2;
        self->x2 = self->x1;
        self->x1 = in[i];
        self->y2 = self->y1;
        self->base.data[i] = self->y1 = val;
    }
}

static void but_br_select_mode(asig_but_br *self)
{
    int procmode;
    procmode = (self->freq_stream != NULL) + (self->q_stream != NULL) * 10;

    switch (procmode)
    {
        case 0:
            self->process = but_br_filters_ii;
            break;

        case 1:
            self->process = but_br_filters_ai;
            break;

        case 10:
            self->process = but_br_filters_ia;
            break;

        case 11:
            self->process = but_br_filters_aa;
            break;
    }

}

static void process_callback(void *object)
{
    asig_but_br_process(object);
}

asig_status asig_but_br_init(
    asig_but_br *self,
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

    self->last_freq = self->last_q = -1.0;
    self->x1 = self->x2 = self->y1 = self->y2 = 0.0;
    self->a0 = self->a1 = self->a2 = self->b1 = self->b2 = 0.0;
    self->nyquist = (asig_sample)self->base.sr * 0.49;
    self->pi_on_sr = 3.1415926535897932384626433832795 / (asig_sample)self->base.sr;
    self->freq = 1000;
    self->q = 1;
    self->input = input;
    but_br_select_mode(self);

    return ASIG_OK;
}

asig_status asig_but_br_init_from_server(
    asig_but_br *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_but_br_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_but_br_destroy(asig_but_br *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_but_br_process(asig_but_br *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_but_br_set_input(asig_but_br *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_but_br_set_freq(asig_but_br *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = value;
    self->freq_stream = source;
    but_br_select_mode(self);

    return ASIG_OK;
}

asig_status asig_but_br_set_q(asig_but_br *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->q = value;
    self->q_stream = source;
    but_br_select_mode(self);

    return ASIG_OK;
}

