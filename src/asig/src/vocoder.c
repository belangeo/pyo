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

#include "vocoder.h"
#include "cache_layout_internal.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Build-selected mathematical operations preserve legacy sample precision. */
#ifdef ASIG_USE_DOUBLE
#define FILTER_COS cos
#define FILTER_EXP exp
#define FILTER_POW pow
#define FILTER_SIN sin
#else
#define FILTER_COS cosf
#define FILTER_EXP expf
#define FILTER_POW powf
#define FILTER_SIN sinf
#endif // ASIG_USE_DOUBLE

static void vocoder_compute_variables(asig_vocoder *self, asig_sample base, asig_sample spread, asig_sample q)
{
    int i;
    asig_sample w0, c, alpha, freq, invqfac;

    invqfac = 1.0 / (2.0 * q);

    for (i = 0; i < self->stages; i++)
    {
        freq = base * FILTER_POW(i + 1, spread);

        if (freq <= 10)
        {
            freq = 10.0;
        }
        else if (freq >= self->nyquist)
        {
            freq = self->nyquist;
        }

        w0 = self->two_pi_on_sr * freq;
        c = FILTER_COS(w0);
        alpha = FILTER_SIN(w0) * invqfac;
        self->b0[i] = alpha;
        self->b2[i] = -alpha;
        self->a0[i] = 1.0 / (1.0 + alpha); /* Inversed to multiply */
        self->a1[i] = -2.0 * c;
        self->a2[i] = 1.0 - alpha;
    }
}

static void vocoder_filters_iii(asig_vocoder *self)
{
    int i, j, j2;
    asig_sample vin, vout, vin2, vout2, w, w2, freq, spread, q, slope, output, amp;
    const asig_sample *in = self->input->data;
    const asig_sample *in2 = self->input2->data;

    freq = self->freq;
    spread = self->spread;
    q = self->q;

    if (q < 0.1)
    {
        q = 0.1;
    }

    amp = q * 10.0;

    if ((self->slope_stream != NULL) == 0)
    {
        slope = self->slope;
    }
    else
    {
        slope = self->slope_stream->data[0];
    }

    if (slope < 0.0)
    {
        slope = 0.0;
    }
    else if (slope > 1.0)
    {
        slope = 1.0;
    }

    if (slope != self->last_slope)
    {
        self->last_slope = slope;
        self->factor = FILTER_EXP(-1.0 / (self->base.sr / ((slope * 48.0) + 2.0)));
    }

    if (freq != self->last_freq || spread != self->last_spread || q != self->last_q || self->stages != self->last_stages || self->flag)
    {
        self->last_freq = freq;
        self->last_spread = spread;
        self->last_q = q;
        self->last_stages = self->stages;
        self->flag = 0;
        vocoder_compute_variables(self, freq, spread, q);
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        output = 0.0;
        vin = in[i];
        vin2 = in2[i];

        for (j = 0; j < self->stages; j++)
        {
            j2 = j * 2;
            /* Analysis part filter 1 */
            w = ( vin - (self->a1[j] * self->y1[j2]) - (self->a2[j] * self->y2[j2]) )  * self->a0[j];
            vout = (self->b0[j] * w) + (self->b2[j] * self->y2[j2]);
            self->y2[j2] = self->y1[j2];
            self->y1[j2] = w;

            /* Exciter part filter 1 */
            w2 = ( vin2 - (self->a1[j] * self->yy1[j2]) - (self->a2[j] * self->yy2[j2]) ) * self->a0[j];
            vout2 = (self->b0[j] * w2) + (self->b2[j] * self->yy2[j2]);
            self->yy2[j2] = self->yy1[j2];
            self->yy1[j2] = w2;

            j2++;
            /* Analysis part filter 2 */
            w = ( vout - (self->a1[j] * self->y1[j2]) - (self->a2[j] * self->y2[j2]) ) * self->a0[j];
            vout = (self->b0[j] * w) + (self->b2[j] * self->y2[j2]);
            self->y2[j2] = self->y1[j2];
            self->y1[j2] = w;

            /* Exciter part filter 2 */
            w2 = ( vout2 - (self->a1[j] * self->yy1[j2]) - (self->a2[j] * self->yy2[j2]) ) * self->a0[j];
            vout2 = (self->b0[j] * w2) + (self->b2[j] * self->yy2[j2]);
            self->yy2[j2] = self->yy1[j2];
            self->yy1[j2] = w2;

            /* Follower */
            if (vout < 0.0)
            {
                vout = -vout;
            }

            self->follow[j] = vout + self->factor * (self->follow[j] - vout);
            output += vout2 * self->follow[j];
        }

        self->base.data[i] = output * amp;
    }
}

static void vocoder_filters_aii(asig_vocoder *self)
{
    int i, j, j2;
    int count = 0, maxcount = self->base.bufsize / 4;
    asig_sample vin, vout, vin2, vout2, w, w2, spread, q, slope, output, amp;
    const asig_sample *in = self->input->data;
    const asig_sample *in2 = self->input2->data;

    const asig_sample *fr = self->freq_stream->data;
    asig_sample freq = fr[0];
    spread = self->spread;
    q = self->q;

    if (q < 0.1)
    {
        q = 0.1;
    }

    amp = q * 10.0;

    if ((self->slope_stream != NULL) == 0)
    {
        slope = self->slope;
    }
    else
    {
        slope = self->slope_stream->data[0];
    }

    if (slope < 0.0)
    {
        slope = 0.0;
    }
    else if (slope > 1.0)
    {
        slope = 1.0;
    }

    if (slope != self->last_slope)
    {
        self->last_slope = slope;
        self->factor = FILTER_EXP(-1.0 / (self->base.sr / ((slope * 48.0) + 2.0)));
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (count == 0)
        {
            freq = fr[i];
        }
        else if (count >= maxcount)
        {
            count = 0;
        }

        count++;

        if (freq != self->last_freq || spread != self->last_spread || q != self->last_q || self->stages != self->last_stages || self->flag)
        {
            self->last_freq = freq;
            self->last_spread = spread;
            self->last_q = q;
            self->last_stages = self->stages;
            self->flag = 0;
            vocoder_compute_variables(self, freq, spread, q);
        }

        output = 0.0;
        vin = in[i];
        vin2 = in2[i];

        for (j = 0; j < self->stages; j++)
        {
            j2 = j * 2;
            /* Analysis part filter 1 */
            w = ( vin - (self->a1[j] * self->y1[j2]) - (self->a2[j] * self->y2[j2]) )  * self->a0[j];
            vout = (self->b0[j] * w) + (self->b2[j] * self->y2[j2]);
            self->y2[j2] = self->y1[j2];
            self->y1[j2] = w;

            /* Exciter part filter 1 */
            w2 = ( vin2 - (self->a1[j] * self->yy1[j2]) - (self->a2[j] * self->yy2[j2]) ) * self->a0[j];
            vout2 = (self->b0[j] * w2) + (self->b2[j] * self->yy2[j2]);
            self->yy2[j2] = self->yy1[j2];
            self->yy1[j2] = w2;

            j2++;
            /* Analysis part filter 2 */
            w = ( vout - (self->a1[j] * self->y1[j2]) - (self->a2[j] * self->y2[j2]) ) * self->a0[j];
            vout = (self->b0[j] * w) + (self->b2[j] * self->y2[j2]);
            self->y2[j2] = self->y1[j2];
            self->y1[j2] = w;

            /* Exciter part filter 2 */
            w2 = ( vout2 - (self->a1[j] * self->yy1[j2]) - (self->a2[j] * self->yy2[j2]) ) * self->a0[j];
            vout2 = (self->b0[j] * w2) + (self->b2[j] * self->yy2[j2]);
            self->yy2[j2] = self->yy1[j2];
            self->yy1[j2] = w2;

            /* Follower */
            if (vout < 0.0)
            {
                vout = -vout;
            }

            self->follow[j] = vout + self->factor * (self->follow[j] - vout);
            output += vout2 * self->follow[j];
        }

        self->base.data[i] = output * amp;
    }
}

static void vocoder_filters_iai(asig_vocoder *self)
{
    int i, j, j2;
    int count = 0, maxcount = self->base.bufsize / 4;
    asig_sample vin, vout, vin2, vout2, w, w2, freq, q, slope, output, amp;
    const asig_sample *in = self->input->data;
    const asig_sample *in2 = self->input2->data;

    freq = self->freq;
    const asig_sample *sprd = self->spread_stream->data;
    asig_sample spread = sprd[0];
    q = self->q;

    if (q < 0.1)
    {
        q = 0.1;
    }

    amp = q * 10.0;

    if ((self->slope_stream != NULL) == 0)
    {
        slope = self->slope;
    }
    else
    {
        slope = self->slope_stream->data[0];
    }

    if (slope < 0.0)
    {
        slope = 0.0;
    }
    else if (slope > 1.0)
    {
        slope = 1.0;
    }

    if (slope != self->last_slope)
    {
        self->last_slope = slope;
        self->factor = FILTER_EXP(-1.0 / (self->base.sr / ((slope * 48.0) + 2.0)));
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (count == 0)
        {
            spread = sprd[i];
        }
        else if (count >= maxcount)
        {
            count = 0;
        }

        count++;

        if (freq != self->last_freq || spread != self->last_spread || q != self->last_q || self->stages != self->last_stages || self->flag)
        {
            self->last_freq = freq;
            self->last_spread = spread;
            self->last_q = q;
            self->last_stages = self->stages;
            self->flag = 0;
            vocoder_compute_variables(self, freq, spread, q);
        }

        output = 0.0;
        vin = in[i];
        vin2 = in2[i];

        for (j = 0; j < self->stages; j++)
        {
            j2 = j * 2;
            /* Analysis part filter 1 */
            w = ( vin - (self->a1[j] * self->y1[j2]) - (self->a2[j] * self->y2[j2]) )  * self->a0[j];
            vout = (self->b0[j] * w) + (self->b2[j] * self->y2[j2]);
            self->y2[j2] = self->y1[j2];
            self->y1[j2] = w;

            /* Exciter part filter 1 */
            w2 = ( vin2 - (self->a1[j] * self->yy1[j2]) - (self->a2[j] * self->yy2[j2]) ) * self->a0[j];
            vout2 = (self->b0[j] * w2) + (self->b2[j] * self->yy2[j2]);
            self->yy2[j2] = self->yy1[j2];
            self->yy1[j2] = w2;

            j2++;
            /* Analysis part filter 2 */
            w = ( vout - (self->a1[j] * self->y1[j2]) - (self->a2[j] * self->y2[j2]) ) * self->a0[j];
            vout = (self->b0[j] * w) + (self->b2[j] * self->y2[j2]);
            self->y2[j2] = self->y1[j2];
            self->y1[j2] = w;

            /* Exciter part filter 2 */
            w2 = ( vout2 - (self->a1[j] * self->yy1[j2]) - (self->a2[j] * self->yy2[j2]) ) * self->a0[j];
            vout2 = (self->b0[j] * w2) + (self->b2[j] * self->yy2[j2]);
            self->yy2[j2] = self->yy1[j2];
            self->yy1[j2] = w2;

            /* Follower */
            if (vout < 0.0)
            {
                vout = -vout;
            }

            self->follow[j] = vout + self->factor * (self->follow[j] - vout);
            output += vout2 * self->follow[j];
        }

        self->base.data[i] = output * amp;
    }
}

static void vocoder_filters_aai(asig_vocoder *self)
{
    int i, j, j2;
    int count = 0, maxcount = self->base.bufsize / 4;
    asig_sample vin, vout, vin2, vout2, w, w2, q, slope, output, amp;
    const asig_sample *in = self->input->data;
    const asig_sample *in2 = self->input2->data;

    const asig_sample *fr = self->freq_stream->data;
    asig_sample freq = fr[0];
    const asig_sample *sprd = self->spread_stream->data;
    asig_sample spread = sprd[0];
    q = self->q;

    if (q < 0.1)
    {
        q = 0.1;
    }

    amp = q * 10.0;

    if ((self->slope_stream != NULL) == 0)
    {
        slope = self->slope;
    }
    else
    {
        slope = self->slope_stream->data[0];
    }

    if (slope < 0.0)
    {
        slope = 0.0;
    }
    else if (slope > 1.0)
    {
        slope = 1.0;
    }

    if (slope != self->last_slope)
    {
        self->last_slope = slope;
        self->factor = FILTER_EXP(-1.0 / (self->base.sr / ((slope * 48.0) + 2.0)));
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (count == 0)
        {
            freq = fr[i];
            spread = sprd[i];
        }
        else if (count >= maxcount)
        {
            count = 0;
        }

        count++;

        if (freq != self->last_freq || spread != self->last_spread || q != self->last_q || self->stages != self->last_stages || self->flag)
        {
            self->last_freq = freq;
            self->last_spread = spread;
            self->last_q = q;
            self->last_stages = self->stages;
            self->flag = 0;
            vocoder_compute_variables(self, freq, spread, q);
        }

        output = 0.0;
        vin = in[i];
        vin2 = in2[i];

        for (j = 0; j < self->stages; j++)
        {
            j2 = j * 2;
            /* Analysis part filter 1 */
            w = ( vin - (self->a1[j] * self->y1[j2]) - (self->a2[j] * self->y2[j2]) )  * self->a0[j];
            vout = (self->b0[j] * w) + (self->b2[j] * self->y2[j2]);
            self->y2[j2] = self->y1[j2];
            self->y1[j2] = w;

            /* Exciter part filter 1 */
            w2 = ( vin2 - (self->a1[j] * self->yy1[j2]) - (self->a2[j] * self->yy2[j2]) ) * self->a0[j];
            vout2 = (self->b0[j] * w2) + (self->b2[j] * self->yy2[j2]);
            self->yy2[j2] = self->yy1[j2];
            self->yy1[j2] = w2;

            j2++;
            /* Analysis part filter 2 */
            w = ( vout - (self->a1[j] * self->y1[j2]) - (self->a2[j] * self->y2[j2]) ) * self->a0[j];
            vout = (self->b0[j] * w) + (self->b2[j] * self->y2[j2]);
            self->y2[j2] = self->y1[j2];
            self->y1[j2] = w;

            /* Exciter part filter 2 */
            w2 = ( vout2 - (self->a1[j] * self->yy1[j2]) - (self->a2[j] * self->yy2[j2]) ) * self->a0[j];
            vout2 = (self->b0[j] * w2) + (self->b2[j] * self->yy2[j2]);
            self->yy2[j2] = self->yy1[j2];
            self->yy1[j2] = w2;

            /* Follower */
            if (vout < 0.0)
            {
                vout = -vout;
            }

            self->follow[j] = vout + self->factor * (self->follow[j] - vout);
            output += vout2 * self->follow[j];
        }

        self->base.data[i] = output * amp;
    }
}

static void vocoder_filters_iia(asig_vocoder *self)
{
    int i, j, j2;
    int count = 0, maxcount = self->base.bufsize / 4;
    asig_sample vin, vout, vin2, vout2, w, w2, freq, spread, slope, output, amp = 1.0;
    const asig_sample *in = self->input->data;
    const asig_sample *in2 = self->input2->data;

    freq = self->freq;
    spread = self->spread;
    const asig_sample *qstr = self->q_stream->data;
    asig_sample q = qstr[0];

    if ((self->slope_stream != NULL) == 0)
    {
        slope = self->slope;
    }
    else
    {
        slope = self->slope_stream->data[0];
    }

    if (slope < 0.0)
    {
        slope = 0.0;
    }
    else if (slope > 1.0)
    {
        slope = 1.0;
    }

    if (slope != self->last_slope)
    {
        self->last_slope = slope;
        self->factor = FILTER_EXP(-1.0 / (self->base.sr / ((slope * 48.0) + 2.0)));
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (count == 0)
        {
            q = qstr[i];

            if (q < 0.1)
            {
                q = 0.1;
            }

            amp = q * 10.0;
        }
        else if (count >= maxcount)
        {
            count = 0;
        }

        count++;

        if (freq != self->last_freq || spread != self->last_spread || q != self->last_q || self->stages != self->last_stages || self->flag)
        {
            self->last_freq = freq;
            self->last_spread = spread;
            self->last_q = q;
            self->last_stages = self->stages;
            self->flag = 0;
            vocoder_compute_variables(self, freq, spread, q);
        }

        output = 0.0;
        vin = in[i];
        vin2 = in2[i];

        for (j = 0; j < self->stages; j++)
        {
            j2 = j * 2;
            /* Analysis part filter 1 */
            w = ( vin - (self->a1[j] * self->y1[j2]) - (self->a2[j] * self->y2[j2]) )  * self->a0[j];
            vout = (self->b0[j] * w) + (self->b2[j] * self->y2[j2]);
            self->y2[j2] = self->y1[j2];
            self->y1[j2] = w;

            /* Exciter part filter 1 */
            w2 = ( vin2 - (self->a1[j] * self->yy1[j2]) - (self->a2[j] * self->yy2[j2]) ) * self->a0[j];
            vout2 = (self->b0[j] * w2) + (self->b2[j] * self->yy2[j2]);
            self->yy2[j2] = self->yy1[j2];
            self->yy1[j2] = w2;

            j2++;
            /* Analysis part filter 2 */
            w = ( vout - (self->a1[j] * self->y1[j2]) - (self->a2[j] * self->y2[j2]) ) * self->a0[j];
            vout = (self->b0[j] * w) + (self->b2[j] * self->y2[j2]);
            self->y2[j2] = self->y1[j2];
            self->y1[j2] = w;

            /* Exciter part filter 2 */
            w2 = ( vout2 - (self->a1[j] * self->yy1[j2]) - (self->a2[j] * self->yy2[j2]) ) * self->a0[j];
            vout2 = (self->b0[j] * w2) + (self->b2[j] * self->yy2[j2]);
            self->yy2[j2] = self->yy1[j2];
            self->yy1[j2] = w2;

            /* Follower */
            if (vout < 0.0)
            {
                vout = -vout;
            }

            self->follow[j] = vout + self->factor * (self->follow[j] - vout);
            output += vout2 * self->follow[j];
        }

        self->base.data[i] = output * amp;
    }
}

static void vocoder_filters_aia(asig_vocoder *self)
{
    int i, j, j2;
    int count = 0, maxcount = self->base.bufsize / 4;
    asig_sample vin, vout, vin2, vout2, w, w2, spread, slope, output, amp = 1.0;
    const asig_sample *in = self->input->data;
    const asig_sample *in2 = self->input2->data;

    const asig_sample *fr = self->freq_stream->data;
    asig_sample freq = fr[0];
    spread = self->spread;
    const asig_sample *qstr = self->q_stream->data;
    asig_sample q = qstr[0];

    if ((self->slope_stream != NULL) == 0)
    {
        slope = self->slope;
    }
    else
    {
        slope = self->slope_stream->data[0];
    }

    if (slope < 0.0)
    {
        slope = 0.0;
    }
    else if (slope > 1.0)
    {
        slope = 1.0;
    }

    if (slope != self->last_slope)
    {
        self->last_slope = slope;
        self->factor = FILTER_EXP(-1.0 / (self->base.sr / ((slope * 48.0) + 2.0)));
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (count == 0)
        {
            freq = fr[i];
            q = qstr[i];

            if (q < 0.1)
            {
                q = 0.1;
            }

            amp = q * 10.0;
        }
        else if (count >= maxcount)
        {
            count = 0;
        }

        count++;

        if (freq != self->last_freq || spread != self->last_spread || q != self->last_q || self->stages != self->last_stages || self->flag)
        {
            self->last_freq = freq;
            self->last_spread = spread;
            self->last_q = q;
            self->last_stages = self->stages;
            self->flag = 0;
            vocoder_compute_variables(self, freq, spread, q);
        }

        output = 0.0;
        vin = in[i];
        vin2 = in2[i];

        for (j = 0; j < self->stages; j++)
        {
            j2 = j * 2;
            /* Analysis part filter 1 */
            w = ( vin - (self->a1[j] * self->y1[j2]) - (self->a2[j] * self->y2[j2]) )  * self->a0[j];
            vout = (self->b0[j] * w) + (self->b2[j] * self->y2[j2]);
            self->y2[j2] = self->y1[j2];
            self->y1[j2] = w;

            /* Exciter part filter 1 */
            w2 = ( vin2 - (self->a1[j] * self->yy1[j2]) - (self->a2[j] * self->yy2[j2]) ) * self->a0[j];
            vout2 = (self->b0[j] * w2) + (self->b2[j] * self->yy2[j2]);
            self->yy2[j2] = self->yy1[j2];
            self->yy1[j2] = w2;

            j2++;
            /* Analysis part filter 2 */
            w = ( vout - (self->a1[j] * self->y1[j2]) - (self->a2[j] * self->y2[j2]) ) * self->a0[j];
            vout = (self->b0[j] * w) + (self->b2[j] * self->y2[j2]);
            self->y2[j2] = self->y1[j2];
            self->y1[j2] = w;

            /* Exciter part filter 2 */
            w2 = ( vout2 - (self->a1[j] * self->yy1[j2]) - (self->a2[j] * self->yy2[j2]) ) * self->a0[j];
            vout2 = (self->b0[j] * w2) + (self->b2[j] * self->yy2[j2]);
            self->yy2[j2] = self->yy1[j2];
            self->yy1[j2] = w2;

            /* Follower */
            if (vout < 0.0)
            {
                vout = -vout;
            }

            self->follow[j] = vout + self->factor * (self->follow[j] - vout);
            output += vout2 * self->follow[j];
        }

        self->base.data[i] = output * amp;
    }
}

static void vocoder_filters_iaa(asig_vocoder *self)
{
    int i, j, j2;
    int count = 0, maxcount = self->base.bufsize / 4;
    asig_sample vin, vout, vin2, vout2, w, w2, freq, slope, output, amp = 1.0;
    const asig_sample *in = self->input->data;
    const asig_sample *in2 = self->input2->data;

    freq = self->freq;
    const asig_sample *sprd = self->spread_stream->data;
    asig_sample spread = sprd[0];
    const asig_sample *qstr = self->q_stream->data;
    asig_sample q = qstr[0];

    if ((self->slope_stream != NULL) == 0)
    {
        slope = self->slope;
    }
    else
    {
        slope = self->slope_stream->data[0];
    }

    if (slope < 0.0)
    {
        slope = 0.0;
    }
    else if (slope > 1.0)
    {
        slope = 1.0;
    }

    if (slope != self->last_slope)
    {
        self->last_slope = slope;
        self->factor = FILTER_EXP(-1.0 / (self->base.sr / ((slope * 48.0) + 2.0)));
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (count == 0)
        {
            spread = sprd[i];
            q = qstr[i];

            if (q < 0.1)
            {
                q = 0.1;
            }

            amp = q * 10.0;
        }
        else if (count >= maxcount)
        {
            count = 0;
        }

        count++;

        if (freq != self->last_freq || spread != self->last_spread || q != self->last_q || self->stages != self->last_stages || self->flag)
        {
            self->last_freq = freq;
            self->last_spread = spread;
            self->last_q = q;
            self->last_stages = self->stages;
            self->flag = 0;
            vocoder_compute_variables(self, freq, spread, q);
        }

        output = 0.0;
        vin = in[i];
        vin2 = in2[i];

        for (j = 0; j < self->stages; j++)
        {
            j2 = j * 2;
            /* Analysis part filter 1 */
            w = ( vin - (self->a1[j] * self->y1[j2]) - (self->a2[j] * self->y2[j2]) )  * self->a0[j];
            vout = (self->b0[j] * w) + (self->b2[j] * self->y2[j2]);
            self->y2[j2] = self->y1[j2];
            self->y1[j2] = w;

            /* Exciter part filter 1 */
            w2 = ( vin2 - (self->a1[j] * self->yy1[j2]) - (self->a2[j] * self->yy2[j2]) ) * self->a0[j];
            vout2 = (self->b0[j] * w2) + (self->b2[j] * self->yy2[j2]);
            self->yy2[j2] = self->yy1[j2];
            self->yy1[j2] = w2;

            j2++;
            /* Analysis part filter 2 */
            w = ( vout - (self->a1[j] * self->y1[j2]) - (self->a2[j] * self->y2[j2]) ) * self->a0[j];
            vout = (self->b0[j] * w) + (self->b2[j] * self->y2[j2]);
            self->y2[j2] = self->y1[j2];
            self->y1[j2] = w;

            /* Exciter part filter 2 */
            w2 = ( vout2 - (self->a1[j] * self->yy1[j2]) - (self->a2[j] * self->yy2[j2]) ) * self->a0[j];
            vout2 = (self->b0[j] * w2) + (self->b2[j] * self->yy2[j2]);
            self->yy2[j2] = self->yy1[j2];
            self->yy1[j2] = w2;

            /* Follower */
            if (vout < 0.0)
            {
                vout = -vout;
            }

            self->follow[j] = vout + self->factor * (self->follow[j] - vout);
            output += vout2 * self->follow[j];
        }

        self->base.data[i] = output * amp;
    }
}

static void vocoder_filters_aaa(asig_vocoder *self)
{
    int i, j, j2;
    int count = 0, maxcount = self->base.bufsize / 4;
    asig_sample vin, vout, vin2, vout2, w, w2, slope, output, amp = 1.0;
    const asig_sample *in = self->input->data;
    const asig_sample *in2 = self->input2->data;

    const asig_sample *fr = self->freq_stream->data;
    asig_sample freq = fr[0];
    const asig_sample *sprd = self->spread_stream->data;
    asig_sample spread = sprd[0];
    const asig_sample *qstr = self->q_stream->data;
    asig_sample q = qstr[0];

    if ((self->slope_stream != NULL) == 0)
    {
        slope = self->slope;
    }
    else
    {
        slope = self->slope_stream->data[0];
    }

    if (slope < 0.0)
    {
        slope = 0.0;
    }
    else if (slope > 1.0)
    {
        slope = 1.0;
    }

    if (slope != self->last_slope)
    {
        self->last_slope = slope;
        self->factor = FILTER_EXP(-1.0 / (self->base.sr / ((slope * 99.0) + 1.0)));
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (count == 0)
        {
            freq = fr[i];
            spread = sprd[i];
            q = qstr[i];

            if (q < 0.1)
            {
                q = 0.1;
            }

            amp = q * 10.0;
        }
        else if (count >= maxcount)
        {
            count = 0;
        }

        count++;

        if (freq != self->last_freq || spread != self->last_spread || q != self->last_q || self->stages != self->last_stages || self->flag)
        {
            self->last_freq = freq;
            self->last_spread = spread;
            self->last_q = q;
            self->last_stages = self->stages;
            self->flag = 0;
            vocoder_compute_variables(self, freq, spread, q);
        }

        output = 0.0;
        vin = in[i];
        vin2 = in2[i];

        for (j = 0; j < self->stages; j++)
        {
            j2 = j * 2;
            /* Analysis part filter 1 */
            w = ( vin - (self->a1[j] * self->y1[j2]) - (self->a2[j] * self->y2[j2]) )  * self->a0[j];
            vout = (self->b0[j] * w) + (self->b2[j] * self->y2[j2]);
            self->y2[j2] = self->y1[j2];
            self->y1[j2] = w;

            /* Exciter part filter 1 */
            w2 = ( vin2 - (self->a1[j] * self->yy1[j2]) - (self->a2[j] * self->yy2[j2]) ) * self->a0[j];
            vout2 = (self->b0[j] * w2) + (self->b2[j] * self->yy2[j2]);
            self->yy2[j2] = self->yy1[j2];
            self->yy1[j2] = w2;

            j2++;
            /* Analysis part filter 2 */
            w = ( vout - (self->a1[j] * self->y1[j2]) - (self->a2[j] * self->y2[j2]) ) * self->a0[j];
            vout = (self->b0[j] * w) + (self->b2[j] * self->y2[j2]);
            self->y2[j2] = self->y1[j2];
            self->y1[j2] = w;

            /* Exciter part filter 2 */
            w2 = ( vout2 - (self->a1[j] * self->yy1[j2]) - (self->a2[j] * self->yy2[j2]) ) * self->a0[j];
            vout2 = (self->b0[j] * w2) + (self->b2[j] * self->yy2[j2]);
            self->yy2[j2] = self->yy1[j2];
            self->yy1[j2] = w2;

            /* Follower */
            if (vout < 0.0)
            {
                vout = -vout;
            }

            self->follow[j] = vout + self->factor * (self->follow[j] - vout);
            output += vout2 * self->follow[j];
        }

        self->base.data[i] = output * amp;
    }
}

static void vocoder_select_mode(asig_vocoder *self)
{
    int procmode;
    procmode = (self->freq_stream != NULL) + (self->spread_stream != NULL) * 10 + (self->q_stream != NULL) * 100;

    switch (procmode)
    {
        case 0:
            self->process = vocoder_filters_iii;
            break;

        case 1:
            self->process = vocoder_filters_aii;
            break;

        case 10:
            self->process = vocoder_filters_iai;
            break;

        case 11:
            self->process = vocoder_filters_aai;
            break;

        case 100:
            self->process = vocoder_filters_iia;
            break;

        case 101:
            self->process = vocoder_filters_aia;
            break;

        case 110:
            self->process = vocoder_filters_iaa;
            break;

        case 111:
            self->process = vocoder_filters_aaa;
            break;
    }

}

static void process_callback(void *object)
{
    asig_vocoder_process(object);
}

asig_status asig_vocoder_set_stages(asig_vocoder *self, int stages)
{
    if (!self || !self->base.data || stages <= 0 || stages > INT_MAX / 14)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    size_t stride = cache_plane_stride((size_t)stages);
    size_t padding = stride - (size_t)stages;
    if ((size_t)stages > (SIZE_MAX / sizeof(asig_sample) - 2 - padding * 10) / 14)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    size_t history_stride = (size_t)stages * 2 + padding;
    size_t count = (size_t)stages * 14 + padding * 10;
    asig_sample *storage = self->base.allocator.alloc(self->base.allocator.context, count * sizeof(*storage));
    if (!storage)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memset(storage, 0, count * sizeof(*storage));
    if (self->storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->storage);
    }

    self->storage = storage;
    self->y1 = storage;
    self->y2 = self->y1 + history_stride;
    self->yy1 = self->y2 + history_stride;
    self->yy2 = self->yy1 + history_stride;
    self->follow = self->yy2 + history_stride;
    self->b0 = self->follow + stride;
    self->b2 = self->b0 + stride;
    self->a0 = self->b2 + stride;
    self->a1 = self->a0 + stride;
    self->a2 = self->a1 + stride;
    self->stages = stages;
    self->flag = 1;

    return ASIG_OK;
}

asig_status asig_vocoder_init(
    asig_vocoder *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_stream *input2,
    int stages,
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
        !asig_stream_is_valid(input2, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->last_freq = self->last_spread = self->last_q = self->last_slope = -1.0;
    self->factor = 0.99;
    self->stages = 24;
    self->last_stages = -1;
    self->flag = 0;
    self->nyquist = (asig_sample)self->base.sr * 0.49;
    self->two_pi_on_sr = (asig_sample)(6.283185307179586476925286766559 / self->base.sr);
    self->freq = 60;
    self->spread = 1.25;
    self->q = 20;
    self->slope = 0.5;
    self->stages = stages;
    self->input = input;
    self->input2 = input2;
    status = asig_vocoder_set_stages(self, stages);
    if (status != ASIG_OK)
    {
        asig_vocoder_destroy(self);

        return status;
    }

    vocoder_select_mode(self);

    return ASIG_OK;
}

asig_status asig_vocoder_init_from_server(
    asig_vocoder *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_stream *input2,
    int stages,
    const asig_allocator *allocator
)
{
    return asig_vocoder_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        input2,
        stages,
        allocator
    );
}

void asig_vocoder_destroy(asig_vocoder *self)
{
    if (!self)
    {
        return;
    }

    if (self->storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->storage);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_vocoder_process(asig_vocoder *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_vocoder_set_input(asig_vocoder *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_vocoder_set_input2(asig_vocoder *self, const asig_stream *input2)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input2, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input2 = input2;

    return ASIG_OK;
}

asig_status asig_vocoder_set_freq(asig_vocoder *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = value;
    self->freq_stream = source;
    vocoder_select_mode(self);

    return ASIG_OK;
}

asig_status asig_vocoder_set_spread(asig_vocoder *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->spread = value;
    self->spread_stream = source;
    vocoder_select_mode(self);

    return ASIG_OK;
}

asig_status asig_vocoder_set_q(asig_vocoder *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->q = value;
    self->q_stream = source;
    vocoder_select_mode(self);

    return ASIG_OK;
}

asig_status asig_vocoder_set_slope(asig_vocoder *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->slope = value;
    self->slope_stream = source;
    vocoder_select_mode(self);

    return ASIG_OK;
}

