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

#include "svf2.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Build-selected mathematical operations preserve legacy sample precision. */
#ifdef ASIG_USE_DOUBLE
#define FILTER_POW pow
#define FILTER_TAN tan
#else
#define FILTER_POW powf
#define FILTER_TAN tanf
#endif // ASIG_USE_DOUBLE

static void svf2_filters_ii(asig_svf2 *self)
{
    int i, j, ipart;
    asig_sample freq, q, shelf, type, wd, wa, fpart;
    asig_sample hp, lp, bp, ubp, bs, notch, peak, ap, ls, hs;
    asig_sample g_d, r_d, k_d;
    asig_sample deflt[11], interp[11];

    const asig_sample *in = self->input->data;

    freq = self->freq;

    if ((self->q_stream != NULL) == 0)
    {
        q = self->q;
    }
    else
    {
        q = self->q_stream->data[0];
    }

    if ((self->shelf_stream != NULL) == 0)
    {
        shelf = self->shelf;
    }
    else
    {
        shelf = self->shelf_stream->data[0];
    }

    type = self->type;

    g_d = r_d = k_d = 0.0;

    if (freq < 0.1)
    {
        freq = 0.1;
    }
    else if (freq > self->base.sr / 2.0)
    {
        freq = self->base.sr / 2.0;
    }

    if (freq != self->last_freq)
    {
        self->last_freq = freq;
        wd = freq * 6.283185307179586476925286766559;
        wa = (2.0 / self->one_over_sr) * FILTER_TAN(wd * self->one_over_sr / 2.0);
        g_d = ((wa * self->one_over_sr / 2.0) - self->g) / self->base.bufsize;
    }

    if (q < 0.5)
    {
        q = 0.5;
    }

    if (q != self->last_q)
    {
        self->last_q = q;
        r_d = ((1.0 / (2.0 * q)) - self->r) / self->base.bufsize;
    }

    if (shelf < -24.0)
    {
        shelf = -24.0;
    }
    else if (shelf > 24.0)
    {
        shelf = 24.0;
    }

    if (shelf != self->last_shelf)
    {
        self->last_shelf = shelf;
        k_d = ((FILTER_POW(10.0, shelf * 0.05) - 1.0) - self->k) / self->base.bufsize;
    }

    if (type < 0.0)
    {
        type = 0.0;
    }
    else if (type >= 10.0)
    {
        type = 10.0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        hp = (in[i] - (2.0 * self->r + self->g) * self->y1 - self->y2) / (1.0 + (2.0 * self->r * self->g) + self->g * self->g);
        bp = hp * self->g + self->y1;
        lp = bp * self->g + self->y2;
        ubp = 2.0 * self->r * bp;
        bs = in[i] + ubp * self->k;
        ls = in[i] + lp * self->k;
        hs = in[i] + hp * self->k;
        notch = in[i] - ubp;
        peak = lp - hp;
        ap = in[i] - (4.0 * self->r * bp);
        self->y1 = self->g * hp + bp;
        self->y2 = self->g * bp + lp;

        self->g += g_d;
        self->r += r_d;
        self->k += k_d;

        // default: lp - bp - hp - hs - bs - ls - notch - peak - ap - ubp
        deflt[0] = lp;
        deflt[1] = bp;
        deflt[2] = hp;
        deflt[3] = hs;
        deflt[4] = bs;
        deflt[5] = ls;
        deflt[6] = notch;
        deflt[7] = peak;
        deflt[8] = ap;
        deflt[9] = ubp;
        deflt[10] = lp;

        for (j = 0; j < 10; j++)
        {
            interp[j] = deflt[self->order[j]];
        }
        interp[10] = interp[0];

        if (!isfinite(type))
        {
            type = 0;
        }

        ipart = type >= 10.0 ? 10 : (int)type;
        fpart = type - ipart;
        if (type >= 10.0)
        {
            self->base.data[i] = interp[0];
        }
        else
        {
            self->base.data[i] = interp[ipart] + (interp[ipart + 1] - interp[ipart]) * fpart;
        }

    }
}

static void svf2_filters_ai(asig_svf2 *self)
{
    int i, j, ipart;
    asig_sample freq, q, shelf, type, wd, wa, fpart;
    asig_sample hp, lp, bp, ubp, bs, notch, peak, ap, ls, hs;
    asig_sample g_d, r_d, k_d;
    asig_sample deflt[11], interp[11];

    const asig_sample *in = self->input->data;

    const asig_sample *fr = self->freq_stream->data;

    if ((self->q_stream != NULL) == 0)
    {
        q = self->q;
    }
    else
    {
        q = self->q_stream->data[0];
    }

    if ((self->shelf_stream != NULL) == 0)
    {
        shelf = self->shelf;
    }
    else
    {
        shelf = self->shelf_stream->data[0];
    }

    type = self->type;

    g_d = r_d = k_d = 0.0;

    if (q < 0.5)
    {
        q = 0.5;
    }

    if (q != self->last_q)
    {
        self->last_q = q;
        r_d = ((1.0 / (2.0 * q)) - self->r) / self->base.bufsize;
    }

    if (shelf < -24.0)
    {
        shelf = -24.0;
    }
    else if (shelf > 24.0)
    {
        shelf = 24.0;
    }

    if (shelf != self->last_shelf)
    {
        self->last_shelf = shelf;
        k_d = ((FILTER_POW(10.0, shelf * 0.05) - 1.0) - self->k) / self->base.bufsize;
    }

    if (type < 0.0)
    {
        type = 0.0;
    }
    else if (type >= 10.0)
    {
        type = 10.0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        freq = fr[i];

        if (freq < 0.1)
        {
            freq = 0.1;
        }
        else if (freq > self->base.sr / 2.0)
        {
            freq = self->base.sr / 2.0;
        }

        if (freq != self->last_freq)
        {
            self->last_freq = freq;
            wd = freq * 6.283185307179586476925286766559;
            wa = (2.0 / self->one_over_sr) * FILTER_TAN(wd * self->one_over_sr / 2.0);
            g_d = ((wa * self->one_over_sr / 2.0) - self->g) / self->base.bufsize;
        }

        hp = (in[i] - (2.0 * self->r + self->g) * self->y1 - self->y2) / (1.0 + (2.0 * self->r * self->g) + self->g * self->g);
        bp = hp * self->g + self->y1;
        lp = bp * self->g + self->y2;
        ubp = 2.0 * self->r * bp;
        bs = in[i] + ubp * self->k;
        ls = in[i] + lp * self->k;
        hs = in[i] + hp * self->k;
        notch = in[i] - ubp;
        peak = lp - hp;
        ap = in[i] - (4.0 * self->r * bp);
        self->y1 = self->g * hp + bp;
        self->y2 = self->g * bp + lp;

        self->g += g_d;
        self->r += r_d;
        self->k += k_d;

        // default: lp - bp - hp - hs - bs - ls - notch - peak - ap - ubp
        deflt[0] = lp;
        deflt[1] = bp;
        deflt[2] = hp;
        deflt[3] = hs;
        deflt[4] = bs;
        deflt[5] = ls;
        deflt[6] = notch;
        deflt[7] = peak;
        deflt[8] = ap;
        deflt[9] = ubp;
        deflt[10] = lp;

        for (j = 0; j < 10; j++)
        {
            interp[j] = deflt[self->order[j]];
        }
        interp[10] = interp[0];

        if (!isfinite(type))
        {
            type = 0;
        }

        ipart = type >= 10.0 ? 10 : (int)type;
        fpart = type - ipart;
        if (type >= 10.0)
        {
            self->base.data[i] = interp[0];
        }
        else
        {
            self->base.data[i] = interp[ipart] + (interp[ipart + 1] - interp[ipart]) * fpart;
        }

    }
}

static void svf2_filters_ia(asig_svf2 *self)
{
    int i, j, ipart;
    asig_sample freq, q, shelf, type, wd, wa, fpart;
    asig_sample hp, lp, bp, ubp, bs, notch, peak, ap, ls, hs;
    asig_sample g_d, r_d, k_d;
    asig_sample deflt[11], interp[11];

    const asig_sample *in = self->input->data;

    freq = self->freq;

    if ((self->q_stream != NULL) == 0)
    {
        q = self->q;
    }
    else
    {
        q = self->q_stream->data[0];
    }

    if ((self->shelf_stream != NULL) == 0)
    {
        shelf = self->shelf;
    }
    else
    {
        shelf = self->shelf_stream->data[0];
    }

    const asig_sample *tp = self->type_stream->data;

    g_d = r_d = k_d = 0.0;

    if (freq < 0.1)
    {
        freq = 0.1;
    }
    else if (freq > self->base.sr / 2.0)
    {
        freq = self->base.sr / 2.0;
    }

    if (freq != self->last_freq)
    {
        self->last_freq = freq;
        wd = freq * 6.283185307179586476925286766559;
        wa = (2.0 / self->one_over_sr) * FILTER_TAN(wd * self->one_over_sr / 2.0);
        g_d = ((wa * self->one_over_sr / 2.0) - self->g) / self->base.bufsize;
    }

    if (q < 0.5)
    {
        q = 0.5;
    }

    if (q != self->last_q)
    {
        self->last_q = q;
        r_d = ((1.0 / (2.0 * q)) - self->r) / self->base.bufsize;
    }

    if (shelf < -24.0)
    {
        shelf = -24.0;
    }
    else if (shelf > 24.0)
    {
        shelf = 24.0;
    }

    if (shelf != self->last_shelf)
    {
        self->last_shelf = shelf;
        k_d = ((FILTER_POW(10.0, shelf * 0.05) - 1.0) - self->k) / self->base.bufsize;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        hp = (in[i] - (2.0 * self->r + self->g) * self->y1 - self->y2) / (1.0 + (2.0 * self->r * self->g) + self->g * self->g);
        bp = hp * self->g + self->y1;
        lp = bp * self->g + self->y2;
        ubp = 2.0 * self->r * bp;
        bs = in[i] + ubp * self->k;
        ls = in[i] + lp * self->k;
        hs = in[i] + hp * self->k;
        notch = in[i] - ubp;
        peak = lp - hp;
        ap = in[i] - (4.0 * self->r * bp);
        self->y1 = self->g * hp + bp;
        self->y2 = self->g * bp + lp;

        self->g += g_d;
        self->r += r_d;
        self->k += k_d;

        // default: lp - bp - hp - hs - bs - ls - notch - peak - ap - ubp
        deflt[0] = lp;
        deflt[1] = bp;
        deflt[2] = hp;
        deflt[3] = hs;
        deflt[4] = bs;
        deflt[5] = ls;
        deflt[6] = notch;
        deflt[7] = peak;
        deflt[8] = ap;
        deflt[9] = ubp;
        deflt[10] = lp;

        for (j = 0; j < 10; j++)
        {
            interp[j] = deflt[self->order[j]];
        }
        interp[10] = interp[0];

        type = tp[i];

        if (type < 0.0)
        {
            type = 0.0;
        }
        else if (type >= 10.0)
        {
            type = 10.0;
        }

        if (!isfinite(type))
        {
            type = 0;
        }

        ipart = type >= 10.0 ? 10 : (int)type;
        fpart = type - ipart;
        if (type >= 10.0)
        {
            self->base.data[i] = interp[0];
        }
        else
        {
            self->base.data[i] = interp[ipart] + (interp[ipart + 1] - interp[ipart]) * fpart;
        }

    }
}

static void svf2_filters_aa(asig_svf2 *self)
{
    int i, j, ipart;
    asig_sample freq, q, shelf, type, wd, wa, fpart;
    asig_sample hp, lp, bp, ubp, bs, notch, peak, ap, ls, hs;
    asig_sample g_d, r_d, k_d;
    asig_sample deflt[11], interp[11];

    const asig_sample *in = self->input->data;

    const asig_sample *fr = self->freq_stream->data;

    if ((self->q_stream != NULL) == 0)
    {
        q = self->q;
    }
    else
    {
        q = self->q_stream->data[0];
    }

    if ((self->shelf_stream != NULL) == 0)
    {
        shelf = self->shelf;
    }
    else
    {
        shelf = self->shelf_stream->data[0];
    }

    const asig_sample *tp = self->type_stream->data;

    g_d = r_d = k_d = 0.0;

    if (q < 0.5)
    {
        q = 0.5;
    }

    if (q != self->last_q)
    {
        self->last_q = q;
        r_d = ((1.0 / (2.0 * q)) - self->r) / self->base.bufsize;
    }

    if (shelf < -24.0)
    {
        shelf = -24.0;
    }
    else if (shelf > 24.0)
    {
        shelf = 24.0;
    }

    if (shelf != self->last_shelf)
    {
        self->last_shelf = shelf;
        k_d = ((FILTER_POW(10.0, shelf * 0.05) - 1.0) - self->k) / self->base.bufsize;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        freq = fr[i];

        if (freq < 0.1)
        {
            freq = 0.1;
        }
        else if (freq > self->base.sr / 2.0)
        {
            freq = self->base.sr / 2.0;
        }

        if (freq != self->last_freq)
        {
            self->last_freq = freq;
            wd = freq * 6.283185307179586476925286766559;
            wa = (2.0 / self->one_over_sr) * FILTER_TAN(wd * self->one_over_sr / 2.0);
            g_d = ((wa * self->one_over_sr / 2.0) - self->g) / self->base.bufsize;
        }

        hp = (in[i] - (2.0 * self->r + self->g) * self->y1 - self->y2) / (1.0 + (2.0 * self->r * self->g) + self->g * self->g);
        bp = hp * self->g + self->y1;
        lp = bp * self->g + self->y2;
        ubp = 2.0 * self->r * bp;
        bs = in[i] + ubp * self->k;
        ls = in[i] + lp * self->k;
        hs = in[i] + hp * self->k;
        notch = in[i] - ubp;
        peak = lp - hp;
        ap = in[i] - (4.0 * self->r * bp);
        self->y1 = self->g * hp + bp;
        self->y2 = self->g * bp + lp;

        self->g += g_d;
        self->r += r_d;
        self->k += k_d;

        // default: lp - bp - hp - hs - bs - ls - notch - peak - ap - ubp
        deflt[0] = lp;
        deflt[1] = bp;
        deflt[2] = hp;
        deflt[3] = hs;
        deflt[4] = bs;
        deflt[5] = ls;
        deflt[6] = notch;
        deflt[7] = peak;
        deflt[8] = ap;
        deflt[9] = ubp;
        deflt[10] = lp;

        for (j = 0; j < 10; j++)
        {
            interp[j] = deflt[self->order[j]];
        }
        interp[10] = interp[0];

        type = tp[i];

        if (type < 0.0)
        {
            type = 0.0;
        }
        else if (type >= 10.0)
        {
            type = 10.0;
        }

        if (!isfinite(type))
        {
            type = 0;
        }

        ipart = type >= 10.0 ? 10 : (int)type;
        fpart = type - ipart;
        if (type >= 10.0)
        {
            self->base.data[i] = interp[0];
        }
        else
        {
            self->base.data[i] = interp[ipart] + (interp[ipart + 1] - interp[ipart]) * fpart;
        }

    }
}

static void svf2_select_mode(asig_svf2 *self)
{
    int procmode;
    procmode = (self->freq_stream != NULL) + (self->type_stream != NULL) * 10;

    switch (procmode)
    {
        case 0:
            self->process = svf2_filters_ii;
            break;

        case 1:
            self->process = svf2_filters_ai;
            break;

        case 10:
            self->process = svf2_filters_ia;
            break;

        case 11:
            self->process = svf2_filters_aa;
            break;
    }

}

static void process_callback(void *object)
{
    asig_svf2_process(object);
}

asig_status asig_svf2_init(
    asig_svf2 *self,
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

    self->y1 = self->y2 = 0.0;
    self->g = self->r = 0.0;
    self->k = 0.0;
    self->last_freq = self->last_q = self->last_shelf = -1.0;
    self->one_over_sr = 1.0 / (asig_sample)self->base.sr;
    self->freq = 1000;
    self->shelf = -3.0;
    self->q = 1;
    self->type = 0;
    self->input = input;
    for (int i = 0; i < 10; i++)
    {
        self->order[i] = i;
    }

    svf2_select_mode(self);

    return ASIG_OK;
}

asig_status asig_svf2_init_from_server(
    asig_svf2 *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_svf2_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_svf2_destroy(asig_svf2 *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_svf2_process(asig_svf2 *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_svf2_set_input(asig_svf2 *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_svf2_set_freq(asig_svf2 *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = value;
    self->freq_stream = source;
    svf2_select_mode(self);

    return ASIG_OK;
}

asig_status asig_svf2_set_shelf(asig_svf2 *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->shelf = value;
    self->shelf_stream = source;
    svf2_select_mode(self);

    return ASIG_OK;
}

asig_status asig_svf2_set_q(asig_svf2 *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->q = value;
    self->q_stream = source;
    svf2_select_mode(self);

    return ASIG_OK;
}

asig_status asig_svf2_set_type(asig_svf2 *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)) || (!source && isnan(value)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->type = value;
    self->type_stream = source;
    svf2_select_mode(self);

    return ASIG_OK;
}

asig_status asig_svf2_set_order(asig_svf2 *self, const int *order, size_t count)
{
    if (!self || !self->base.data || count > 10 || (count && !order))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (size_t i = 0; i < count; i++)
    {
        if (order[i] < 0 || order[i] > 9)
        {
            return ASIG_INVALID_ARGUMENT;
        }
    }

    if (count)
    {
        memcpy(self->order, order, count * sizeof(*order));
    }

    if (count < 10)
    {
        self->order[count] = self->order[0];
    }

    return ASIG_OK;
}
