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

#include "allpass_wg.h"

#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

/* Original sample-precision allpass detuning factors. */
static const asig_sample alp_chorus_factor[3] = {1.0, 0.9981, 0.9957};
/* Original allpass feedback coefficient. */
static const asig_sample alp_feedback = 0.3;

static int allpass_indices_are_valid(const asig_allpass_wg *self, asig_sample alpdetune)
{
    if (!isfinite(alpdetune))
    {
        return 0;
    }

    for (int i = 0; i < 3; i++)
    {
        asig_sample position = self->allpass_in_count[i] - (alpdetune * alp_chorus_factor[i]);
        if (position < 0)
        {
            position += self->allpass_size;
        }

        if (!isfinite(position) || position <= -1 || (double)position >= (double)self->allpass_size + 1)
        {
            return 0;
        }
    }

    return 1;
}

static void asig_allpass_wg_process_iii(asig_allpass_wg *self)
{
    int i, j;
    long ind;
    asig_sample val, y, xind, sampdel, frac, freqshift, alpsampdel, alpsampdelin, alpdetune;

    asig_sample *in = self->input->data;
    asig_sample fr = self->freq;
    asig_sample feed = self->feed;
    asig_sample detune = self->detune;

    /* Check boundaries */
    if (fr < self->min_freq)
    {
        fr = self->min_freq;
    }
    else if (fr >= self->nyquist)
    {
        fr = self->nyquist;
    }

    feed *= 0.4525;

    if (feed > 0.4525)
    {
        feed = 0.4525;
    }
    else if (feed < 0)
    {
        feed = 0;
    }

    freqshift = detune * 0.5 + 1.;
    detune = detune * 0.95 + 0.05;

    if (detune < 0.05)
    {
        detune = 0.05;
    }
    else if (detune > 1.0)
    {
        detune = 1.0;
    }

    sampdel = self->base.sr / (fr * freqshift);
    alpdetune = detune * self->allpass_size;

    for (i = 0; i < self->base.bufsize; i++)
    {
        /* pick a new value in the delay line */
        xind = self->in_count - sampdel;

        if (xind < 0)
        {
            xind += self->size;
        }

        if (!isfinite(xind) || xind <= -1 || (double)xind >= (double)self->size + 1)
        {
            self->base.data[i] = 0;
            continue;
        }

        if (!allpass_indices_are_valid(self, alpdetune))
        {
            self->base.data[i] = 0;
            continue;
        }

        ind = (long)xind;
        frac = xind - ind;
        val = self->buffer[ind] + (self->buffer[ind + 1] - self->buffer[ind]) * frac;

        /* all-pass filter */
        for (j = 0; j < 3; j++)
        {
            xind = self->allpass_in_count[j] - (alpdetune * alp_chorus_factor[j]);

            if (xind < 0)
            {
                xind += self->allpass_size;
            }

            ind = (long)xind;
            frac = xind - ind;
            alpsampdel = self->allpass_buffer[j][ind] +
                (self->allpass_buffer[j][ind + 1] - self->allpass_buffer[j][ind]) * frac;
            alpsampdelin = val + ((val - alpsampdel) * alp_feedback);
            val = alpsampdelin * alp_feedback + alpsampdel;
            /* write current allpass value in the allpass delay line */
            self->allpass_buffer[j][self->allpass_in_count[j]] = alpsampdelin;

            if (self->allpass_in_count[j] == 0)
            {
                self->allpass_buffer[j][self->allpass_size] = alpsampdelin;
            }

            self->allpass_in_count[j]++;

            if (self->allpass_in_count[j] == self->allpass_size)
            {
                self->allpass_in_count[j] = 0;
            }

        }

        /* DC filtering and output */
        y = val - self->xn1 + 0.995 * self->yn1;
        self->xn1 = val;
        self->base.data[i] = self->yn1 = y;

        /* write current value in the delay line */
        self->buffer[self->in_count] = in[i] + val * feed;

        if (self->in_count == 0)
        {
            self->buffer[self->size] = self->buffer[0];
        }

        self->in_count++;

        if (self->in_count == self->size)
        {
            self->in_count = 0;
        }

    }
}

static void asig_allpass_wg_process_aii(asig_allpass_wg *self)
{
    int i, j;
    long ind;
    asig_sample val, y, xind, sampdel, frac, fr, freqshift, alpsampdel, alpsampdelin, alpdetune;

    asig_sample *in = self->input->data;
    asig_sample *freq = self->freq_stream->data;
    asig_sample feed = self->feed;
    asig_sample detune = self->detune;

    feed *= 0.4525;

    if (feed > 0.4525)
    {
        feed = 0.4525;
    }
    else if (feed < 0)
    {
        feed = 0;
    }

    freqshift = detune * 0.5 + 1.;
    detune = detune * 0.95 + 0.05;

    if (detune < 0.05)
    {
        detune = 0.05;
    }
    else if (detune > 1.0)
    {
        detune = 1.0;
    }

    alpdetune = detune * self->allpass_size;

    for (i = 0; i < self->base.bufsize; i++)
    {
        fr = freq[i];

        if (fr < self->min_freq)
        {
            fr = self->min_freq;
        }
        else if (fr >= self->nyquist)
        {
            fr = self->nyquist;
        }

        /* pick a new value in the delay line */
        sampdel = self->base.sr / (fr * freqshift);
        xind = self->in_count - sampdel;

        if (xind < 0)
        {
            xind += self->size;
        }

        if (!isfinite(xind) || xind <= -1 || (double)xind >= (double)self->size + 1)
        {
            self->base.data[i] = 0;
            continue;
        }

        if (!allpass_indices_are_valid(self, alpdetune))
        {
            self->base.data[i] = 0;
            continue;
        }

        ind = (long)xind;
        frac = xind - ind;
        val = self->buffer[ind] + (self->buffer[ind + 1] - self->buffer[ind]) * frac;

        /* all-pass filter */
        for (j = 0; j < 3; j++)
        {
            xind = self->allpass_in_count[j] - (alpdetune * alp_chorus_factor[j]);

            if (xind < 0)
            {
                xind += self->allpass_size;
            }

            ind = (long)xind;
            frac = xind - ind;
            alpsampdel = self->allpass_buffer[j][ind] +
                (self->allpass_buffer[j][ind + 1] - self->allpass_buffer[j][ind]) * frac;
            alpsampdelin = val + ((val - alpsampdel) * alp_feedback);
            val = alpsampdelin * alp_feedback + alpsampdel;
            /* write current allpass value in the allpass delay line */
            self->allpass_buffer[j][self->allpass_in_count[j]] = alpsampdelin;

            if (self->allpass_in_count[j] == 0)
            {
                self->allpass_buffer[j][self->allpass_size] = alpsampdelin;
            }

            self->allpass_in_count[j]++;

            if (self->allpass_in_count[j] == self->allpass_size)
            {
                self->allpass_in_count[j] = 0;
            }

        }

        /* DC filtering and output */
        y = val - self->xn1 + 0.995 * self->yn1;
        self->xn1 = val;
        self->base.data[i] = self->yn1 = y;

        /* write current value in the delay line */
        self->buffer[self->in_count] = in[i] + val * feed;

        if (self->in_count == 0)
        {
            self->buffer[self->size] = self->buffer[0];
        }

        self->in_count++;

        if (self->in_count == self->size)
        {
            self->in_count = 0;
        }

    }
}

static void asig_allpass_wg_process_iai(asig_allpass_wg *self)
{
    int i, j;
    long ind;
    asig_sample val, y, xind, sampdel, frac, feed, freqshift, alpsampdel, alpsampdelin, alpdetune;

    asig_sample *in = self->input->data;
    asig_sample fr = self->freq;
    asig_sample *fdb = self->feed_stream->data;
    asig_sample detune = self->detune;

    /* Check boundaries */
    if (fr < self->min_freq)
    {
        fr = self->min_freq;
    }
    else if (fr >= self->nyquist)
    {
        fr = self->nyquist;
    }

    freqshift = detune * 0.5 + 1.;
    detune = detune * 0.95 + 0.05;

    if (detune < 0.05)
    {
        detune = 0.05;
    }
    else if (detune > 1.0)
    {
        detune = 1.0;
    }

    sampdel = self->base.sr / (fr * freqshift);
    alpdetune = detune * self->allpass_size;

    for (i = 0; i < self->base.bufsize; i++)
    {
        feed = fdb[i] * 0.4525;

        if (feed > 0.4525)
        {
            feed = 0.4525;
        }
        else if (feed < 0)
        {
            feed = 0;
        }

        /* pick a new value in the delay line */
        xind = self->in_count - sampdel;

        if (xind < 0)
        {
            xind += self->size;
        }

        if (!isfinite(xind) || xind <= -1 || (double)xind >= (double)self->size + 1)
        {
            self->base.data[i] = 0;
            continue;
        }

        if (!allpass_indices_are_valid(self, alpdetune))
        {
            self->base.data[i] = 0;
            continue;
        }

        ind = (long)xind;
        frac = xind - ind;
        val = self->buffer[ind] + (self->buffer[ind + 1] - self->buffer[ind]) * frac;

        /* all-pass filter */
        for (j = 0; j < 3; j++)
        {
            xind = self->allpass_in_count[j] - (alpdetune * alp_chorus_factor[j]);

            if (xind < 0)
            {
                xind += self->allpass_size;
            }

            ind = (long)xind;
            frac = xind - ind;
            alpsampdel = self->allpass_buffer[j][ind] +
                (self->allpass_buffer[j][ind + 1] - self->allpass_buffer[j][ind]) * frac;
            alpsampdelin = val + ((val - alpsampdel) * alp_feedback);
            val = alpsampdelin * alp_feedback + alpsampdel;
            /* write current allpass value in the allpass delay line */
            self->allpass_buffer[j][self->allpass_in_count[j]] = alpsampdelin;

            if (self->allpass_in_count[j] == 0)
            {
                self->allpass_buffer[j][self->allpass_size] = alpsampdelin;
            }

            self->allpass_in_count[j]++;

            if (self->allpass_in_count[j] == self->allpass_size)
            {
                self->allpass_in_count[j] = 0;
            }

        }

        /* DC filtering and output */
        y = val - self->xn1 + 0.995 * self->yn1;
        self->xn1 = val;
        self->base.data[i] = self->yn1 = y;

        /* write current value in the delay line */
        self->buffer[self->in_count] = in[i] + val * feed;

        if (self->in_count == 0)
        {
            self->buffer[self->size] = self->buffer[0];
        }

        self->in_count++;

        if (self->in_count == self->size)
        {
            self->in_count = 0;
        }

    }
}

static void asig_allpass_wg_process_aai(asig_allpass_wg *self)
{
    int i, j;
    long ind;
    asig_sample val, y, xind, sampdel, frac, fr, feed, freqshift, alpsampdel, alpsampdelin, alpdetune;

    asig_sample *in = self->input->data;
    asig_sample *freq = self->freq_stream->data;
    asig_sample *fdb = self->feed_stream->data;
    asig_sample detune = self->detune;

    freqshift = detune * 0.5 + 1.;
    detune = detune * 0.95 + 0.05;

    if (detune < 0.05)
    {
        detune = 0.05;
    }
    else if (detune > 1.0)
    {
        detune = 1.0;
    }

    alpdetune = detune * self->allpass_size;

    for (i = 0; i < self->base.bufsize; i++)
    {
        fr = freq[i];

        if (fr < self->min_freq)
        {
            fr = self->min_freq;
        }
        else if (fr >= self->nyquist)
        {
            fr = self->nyquist;
        }

        feed = fdb[i] * 0.4525;

        if (feed > 0.4525)
        {
            feed = 0.4525;
        }
        else if (feed < 0)
        {
            feed = 0;
        }

        /* pick a new value in the delay line */
        sampdel = self->base.sr / (fr * freqshift);
        xind = self->in_count - sampdel;

        if (xind < 0)
        {
            xind += self->size;
        }

        if (!isfinite(xind) || xind <= -1 || (double)xind >= (double)self->size + 1)
        {
            self->base.data[i] = 0;
            continue;
        }

        if (!allpass_indices_are_valid(self, alpdetune))
        {
            self->base.data[i] = 0;
            continue;
        }

        ind = (long)xind;
        frac = xind - ind;
        val = self->buffer[ind] + (self->buffer[ind + 1] - self->buffer[ind]) * frac;

        /* all-pass filter */
        for (j = 0; j < 3; j++)
        {
            xind = self->allpass_in_count[j] - (alpdetune * alp_chorus_factor[j]);

            if (xind < 0)
            {
                xind += self->allpass_size;
            }

            ind = (long)xind;
            frac = xind - ind;
            alpsampdel = self->allpass_buffer[j][ind] +
                (self->allpass_buffer[j][ind + 1] - self->allpass_buffer[j][ind]) * frac;
            alpsampdelin = val + ((val - alpsampdel) * alp_feedback);
            val = alpsampdelin * alp_feedback + alpsampdel;
            /* write current allpass value in the allpass delay line */
            self->allpass_buffer[j][self->allpass_in_count[j]] = alpsampdelin;

            if (self->allpass_in_count[j] == 0)
            {
                self->allpass_buffer[j][self->allpass_size] = alpsampdelin;
            }

            self->allpass_in_count[j]++;

            if (self->allpass_in_count[j] == self->allpass_size)
            {
                self->allpass_in_count[j] = 0;
            }

        }

        /* DC filtering and output */
        y = val - self->xn1 + 0.995 * self->yn1;
        self->xn1 = val;
        self->base.data[i] = self->yn1 = y;

        /* write current value in the delay line */
        self->buffer[self->in_count] = in[i] + val * feed;

        if (self->in_count == 0)
        {
            self->buffer[self->size] = self->buffer[0];
        }

        self->in_count++;

        if (self->in_count == self->size)
        {
            self->in_count = 0;
        }

    }
}

static void asig_allpass_wg_process_iia(asig_allpass_wg *self)
{
    int i, j;
    long ind;
    asig_sample val, y, xind, sampdel, frac, detune, freqshift, alpsampdel, alpsampdelin, alpdetune;

    asig_sample *in = self->input->data;
    asig_sample fr = self->freq;
    asig_sample feed = self->feed;
    asig_sample *det = self->detune_stream->data;

    /* Check boundaries */
    if (fr < self->min_freq)
    {
        fr = self->min_freq;
    }
    else if (fr >= self->nyquist)
    {
        fr = self->nyquist;
    }

    feed *= 0.4525;

    if (feed > 0.4525)
    {
        feed = 0.4525;
    }
    else if (feed < 0)
    {
        feed = 0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        detune = det[i];
        freqshift = detune * 0.5 + 1.;
        detune = detune * 0.95 + 0.05;

        if (detune < 0.05)
        {
            detune = 0.05;
        }
        else if (detune > 1.0)
        {
            detune = 1.0;
        }

        /* pick a new value in the delay line */
        sampdel = self->base.sr / (fr * freqshift);
        xind = self->in_count - sampdel;

        if (xind < 0)
        {
            xind += self->size;
        }

        if (!isfinite(xind) || xind <= -1 || (double)xind >= (double)self->size + 1)
        {
            self->base.data[i] = 0;
            continue;
        }

        alpdetune = detune * self->allpass_size;
        if (!allpass_indices_are_valid(self, alpdetune))
        {
            self->base.data[i] = 0;
            continue;
        }

        ind = (long)xind;
        frac = xind - ind;
        val = self->buffer[ind] + (self->buffer[ind + 1] - self->buffer[ind]) * frac;

        /* all-pass filter */

        for (j = 0; j < 3; j++)
        {
            xind = self->allpass_in_count[j] - (alpdetune * alp_chorus_factor[j]);

            if (xind < 0)
            {
                xind += self->allpass_size;
            }

            ind = (long)xind;
            frac = xind - ind;
            alpsampdel = self->allpass_buffer[j][ind] +
                (self->allpass_buffer[j][ind + 1] - self->allpass_buffer[j][ind]) * frac;
            alpsampdelin = val + ((val - alpsampdel) * alp_feedback);
            val = alpsampdelin * alp_feedback + alpsampdel;
            /* write current allpass value in the allpass delay line */
            self->allpass_buffer[j][self->allpass_in_count[j]] = alpsampdelin;

            if (self->allpass_in_count[j] == 0)
            {
                self->allpass_buffer[j][self->allpass_size] = alpsampdelin;
            }

            self->allpass_in_count[j]++;

            if (self->allpass_in_count[j] == self->allpass_size)
            {
                self->allpass_in_count[j] = 0;
            }

        }

        /* DC filtering and output */
        y = val - self->xn1 + 0.995 * self->yn1;
        self->xn1 = val;
        self->base.data[i] = self->yn1 = y;

        /* write current value in the delay line */
        self->buffer[self->in_count] = in[i] + val * feed;

        if (self->in_count == 0)
        {
            self->buffer[self->size] = self->buffer[0];
        }

        self->in_count++;

        if (self->in_count == self->size)
        {
            self->in_count = 0;
        }

    }
}

static void asig_allpass_wg_process_aia(asig_allpass_wg *self)
{
    int i, j;
    long ind;
    asig_sample val, y, xind, sampdel, frac, fr, detune, freqshift, alpsampdel, alpsampdelin, alpdetune;

    asig_sample *in = self->input->data;
    asig_sample *freq = self->freq_stream->data;
    asig_sample feed = self->feed;
    asig_sample *det = self->detune_stream->data;

    feed *= 0.4525;

    if (feed > 0.4525)
    {
        feed = 0.4525;
    }
    else if (feed < 0)
    {
        feed = 0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        fr = freq[i];

        if (fr < self->min_freq)
        {
            fr = self->min_freq;
        }
        else if (fr >= self->nyquist)
        {
            fr = self->nyquist;
        }

        detune = det[i];
        freqshift = detune * 0.5 + 1.;
        detune = detune * 0.95 + 0.05;

        if (detune < 0.05)
        {
            detune = 0.05;
        }
        else if (detune > 1.0)
        {
            detune = 1.0;
        }

        /* pick a new value in the delay line */
        sampdel = self->base.sr / (fr * freqshift);
        xind = self->in_count - sampdel;

        if (xind < 0)
        {
            xind += self->size;
        }

        if (!isfinite(xind) || xind <= -1 || (double)xind >= (double)self->size + 1)
        {
            self->base.data[i] = 0;
            continue;
        }

        alpdetune = detune * self->allpass_size;
        if (!allpass_indices_are_valid(self, alpdetune))
        {
            self->base.data[i] = 0;
            continue;
        }

        ind = (long)xind;
        frac = xind - ind;
        val = self->buffer[ind] + (self->buffer[ind + 1] - self->buffer[ind]) * frac;

        /* all-pass filter */

        for (j = 0; j < 3; j++)
        {
            xind = self->allpass_in_count[j] - (alpdetune * alp_chorus_factor[j]);

            if (xind < 0)
            {
                xind += self->allpass_size;
            }

            ind = (long)xind;
            frac = xind - ind;
            alpsampdel = self->allpass_buffer[j][ind] +
                (self->allpass_buffer[j][ind + 1] - self->allpass_buffer[j][ind]) * frac;
            alpsampdelin = val + ((val - alpsampdel) * alp_feedback);
            val = alpsampdelin * alp_feedback + alpsampdel;
            /* write current allpass value in the allpass delay line */
            self->allpass_buffer[j][self->allpass_in_count[j]] = alpsampdelin;

            if (self->allpass_in_count[j] == 0)
            {
                self->allpass_buffer[j][self->allpass_size] = alpsampdelin;
            }

            self->allpass_in_count[j]++;

            if (self->allpass_in_count[j] == self->allpass_size)
            {
                self->allpass_in_count[j] = 0;
            }

        }

        /* DC filtering and output */
        y = val - self->xn1 + 0.995 * self->yn1;
        self->xn1 = val;
        self->base.data[i] = self->yn1 = y;

        /* write current value in the delay line */
        self->buffer[self->in_count] = in[i] + val * feed;

        if (self->in_count == 0)
        {
            self->buffer[self->size] = self->buffer[0];
        }

        self->in_count++;

        if (self->in_count == self->size)
        {
            self->in_count = 0;
        }

    }
}

static void asig_allpass_wg_process_iaa(asig_allpass_wg *self)
{
    int i, j;
    long ind;
    asig_sample val, y, xind, sampdel, frac, feed, detune, freqshift, alpsampdel, alpsampdelin, alpdetune;

    asig_sample *in = self->input->data;
    asig_sample fr = self->freq;
    asig_sample *fdb = self->feed_stream->data;
    asig_sample *det = self->detune_stream->data;

    /* Check boundaries */
    if (fr < self->min_freq)
    {
        fr = self->min_freq;
    }
    else if (fr >= self->nyquist)
    {
        fr = self->nyquist;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        feed = fdb[i] * 0.4525;

        if (feed > 0.4525)
        {
            feed = 0.4525;
        }
        else if (feed < 0)
        {
            feed = 0;
        }

        detune = det[i];
        freqshift = detune * 0.5 + 1.;
        detune = detune * 0.95 + 0.05;

        if (detune < 0.05)
        {
            detune = 0.05;
        }
        else if (detune > 1.0)
        {
            detune = 1.0;
        }

        /* pick a new value in the delay line */
        sampdel = self->base.sr / (fr * freqshift);
        xind = self->in_count - sampdel;

        if (xind < 0)
        {
            xind += self->size;
        }

        if (!isfinite(xind) || xind <= -1 || (double)xind >= (double)self->size + 1)
        {
            self->base.data[i] = 0;
            continue;
        }

        alpdetune = detune * self->allpass_size;
        if (!allpass_indices_are_valid(self, alpdetune))
        {
            self->base.data[i] = 0;
            continue;
        }

        ind = (long)xind;
        frac = xind - ind;
        val = self->buffer[ind] + (self->buffer[ind + 1] - self->buffer[ind]) * frac;

        /* all-pass filter */

        for (j = 0; j < 3; j++)
        {
            xind = self->allpass_in_count[j] - (alpdetune * alp_chorus_factor[j]);

            if (xind < 0)
            {
                xind += self->allpass_size;
            }

            ind = (long)xind;
            frac = xind - ind;
            alpsampdel = self->allpass_buffer[j][ind] +
                (self->allpass_buffer[j][ind + 1] - self->allpass_buffer[j][ind]) * frac;
            alpsampdelin = val + ((val - alpsampdel) * alp_feedback);
            val = alpsampdelin * alp_feedback + alpsampdel;
            /* write current allpass value in the allpass delay line */
            self->allpass_buffer[j][self->allpass_in_count[j]] = alpsampdelin;

            if (self->allpass_in_count[j] == 0)
            {
                self->allpass_buffer[j][self->allpass_size] = alpsampdelin;
            }

            self->allpass_in_count[j]++;

            if (self->allpass_in_count[j] == self->allpass_size)
            {
                self->allpass_in_count[j] = 0;
            }

        }

        /* DC filtering and output */
        y = val - self->xn1 + 0.995 * self->yn1;
        self->xn1 = val;
        self->base.data[i] = self->yn1 = y;

        /* write current value in the delay line */
        self->buffer[self->in_count] = in[i] + val * feed;

        if (self->in_count == 0)
        {
            self->buffer[self->size] = self->buffer[0];
        }

        self->in_count++;

        if (self->in_count == self->size)
        {
            self->in_count = 0;
        }

    }
}

static void asig_allpass_wg_process_aaa(asig_allpass_wg *self)
{
    int i, j;
    long ind;
    asig_sample val, y, xind, sampdel, frac, fr, feed, detune, freqshift, alpsampdel, alpsampdelin, alpdetune;

    asig_sample *in = self->input->data;
    asig_sample *freq = self->freq_stream->data;
    asig_sample *fdb = self->feed_stream->data;
    asig_sample *det = self->detune_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        fr = freq[i];

        if (fr < self->min_freq)
        {
            fr = self->min_freq;
        }
        else if (fr >= self->nyquist)
        {
            fr = self->nyquist;
        }

        feed = fdb[i] * 0.4525;

        if (feed > 0.4525)
        {
            feed = 0.4525;
        }
        else if (feed < 0)
        {
            feed = 0;
        }

        detune = det[i];
        freqshift = detune * 0.5 + 1.;
        detune = detune * 0.95 + 0.05;

        if (detune < 0.05)
        {
            detune = 0.05;
        }
        else if (detune > 1.0)
        {
            detune = 1.0;
        }

        /* pick a new value in the delay line */
        sampdel = self->base.sr / (fr * freqshift);
        xind = self->in_count - sampdel;

        if (xind < 0)
        {
            xind += self->size;
        }

        if (!isfinite(xind) || xind <= -1 || (double)xind >= (double)self->size + 1)
        {
            self->base.data[i] = 0;
            continue;
        }

        alpdetune = detune * self->allpass_size;
        if (!allpass_indices_are_valid(self, alpdetune))
        {
            self->base.data[i] = 0;
            continue;
        }

        ind = (long)xind;
        frac = xind - ind;
        val = self->buffer[ind] + (self->buffer[ind + 1] - self->buffer[ind]) * frac;

        /* all-pass filter */

        for (j = 0; j < 3; j++)
        {
            xind = self->allpass_in_count[j] - (alpdetune * alp_chorus_factor[j]);

            if (xind < 0)
            {
                xind += self->allpass_size;
            }

            ind = (long)xind;
            frac = xind - ind;
            alpsampdel = self->allpass_buffer[j][ind] +
                (self->allpass_buffer[j][ind + 1] - self->allpass_buffer[j][ind]) * frac;
            alpsampdelin = val + ((val - alpsampdel) * alp_feedback);
            val = alpsampdelin * alp_feedback + alpsampdel;
            /* write current allpass value in the allpass delay line */
            self->allpass_buffer[j][self->allpass_in_count[j]] = alpsampdelin;

            if (self->allpass_in_count[j] == 0)
            {
                self->allpass_buffer[j][self->allpass_size] = alpsampdelin;
            }

            self->allpass_in_count[j]++;

            if (self->allpass_in_count[j] == self->allpass_size)
            {
                self->allpass_in_count[j] = 0;
            }

        }

        /* DC filtering and output */
        y = val - self->xn1 + 0.995 * self->yn1;
        self->xn1 = val;
        self->base.data[i] = self->yn1 = y;

        /* write current value in the delay line */
        self->buffer[self->in_count] = in[i] + val * feed;

        if (self->in_count == 0)
        {
            self->buffer[self->size] = self->buffer[0];
        }

        self->in_count++;

        if (self->in_count == self->size)
        {
            self->in_count = 0;
        }

    }
}

static void select_kernel(asig_allpass_wg *self)
{
    /* Kernel order corresponds to frequency, feedback and detune source bits. */
    static void (*const kernels[8])(asig_allpass_wg *self) = {
        asig_allpass_wg_process_iii,
        asig_allpass_wg_process_aii,
        asig_allpass_wg_process_iai,
        asig_allpass_wg_process_aai,
        asig_allpass_wg_process_iia,
        asig_allpass_wg_process_aia,
        asig_allpass_wg_process_iaa,
        asig_allpass_wg_process_aaa
    };
    int mode = (self->freq_stream != NULL) + 2 * (self->feed_stream != NULL) + 4 * (self->detune_stream != NULL);
    self->kernel = kernels[mode];
}

static void allpass_wg_callback(void *object)
{
    asig_allpass_wg_process(object);
}

static int source_is_valid(const asig_allpass_wg *self, const asig_stream *source)
{
    if (!self || !self->base.data || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return 0;
    }

    uintptr_t address = (uintptr_t)source->data;
    uintptr_t output = (uintptr_t)self->base.data;
    uintptr_t main_delay = (uintptr_t)self->buffer;
    if ((address >= output && address - output < (size_t)self->base.bufsize * sizeof(asig_sample)) ||
        (address >= main_delay && address - main_delay < ((size_t)self->size + 2) * sizeof(asig_sample)))
    {
        return 0;
    }

    for (int i = 0; i < 3; i++)
    {
        uintptr_t allpass_delay = (uintptr_t)self->allpass_buffer[i];
        if (address >= allpass_delay &&
            address - allpass_delay < ((size_t)self->allpass_size + 2) * sizeof(asig_sample))
        {
            return 0;
        }
    }

    return 1;
}

asig_status asig_allpass_wg_init(
    asig_allpass_wg *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    double min_freq,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    asig_sample minimum = (asig_sample)min_freq;
    if (!asig_sample_rate_is_valid(sample_rate) || !isfinite(minimum) || minimum <= 0 ||
        !asig_stream_is_valid(input, frames) || frames <= 0)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    double length = 1.0 / minimum * sample_rate + 0.5;
    double allpass_length = sample_rate * 0.0025;
    if (!isfinite(length) || length < 1 || length > INT_MAX || allpass_length < 1 || allpass_length > INT_MAX ||
        length + 2 > (double)(SIZE_MAX / sizeof(asig_sample)) ||
        allpass_length + 2 > (double)(SIZE_MAX / sizeof(asig_sample)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, allpass_wg_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input = input;
    self->min_freq = minimum;
    self->nyquist = (asig_sample)sample_rate * 0.45;
    self->size = (long)length;
    self->allpass_size = (int)allpass_length;
    self->freq = 100;
    self->detune = 0.5;
    self->buffer = selected.alloc(selected.context, ((size_t)self->size + 2) * sizeof(asig_sample));
    if (!self->buffer)
    {
        asig_allpass_wg_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->buffer, 0, ((size_t)self->size + 2) * sizeof(asig_sample));
    for (int i = 0; i < 3; i++)
    {
        self->allpass_buffer[i] = selected.alloc(
            selected.context,
            ((size_t)self->allpass_size + 2) * sizeof(asig_sample)
        );
        if (!self->allpass_buffer[i])
        {
            asig_allpass_wg_destroy(self);

            return ASIG_OUT_OF_MEMORY;
        }

        memset(self->allpass_buffer[i], 0, ((size_t)self->allpass_size + 2) * sizeof(asig_sample));
    }

    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_allpass_wg_init_from_server(
    asig_allpass_wg *self,
    const asig_server *server,
    const asig_stream *input,
    double min_freq,
    const asig_allocator *allocator
)
{
    return asig_allpass_wg_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        min_freq,
        allocator
    );
}

void asig_allpass_wg_destroy(asig_allpass_wg *self)
{
    if (!self)
    {
        return;
    }

    asig_allocator allocator = self->base.allocator;
    asig_object_destroy(&self->base);
    if (self->buffer)
    {
        allocator.free(allocator.context, self->buffer);
    }

    for (int i = 0; i < 3; i++)
    {
        if (self->allpass_buffer[i])
        {
            allocator.free(allocator.context, self->allpass_buffer[i]);
        }
    }

    memset(self, 0, sizeof(*self));
}

void asig_allpass_wg_reset(asig_allpass_wg *self)
{
    if (!self || !self->buffer)
    {
        return;
    }

    memset(self->buffer, 0, ((size_t)self->size + 2) * sizeof(asig_sample));
    for (int i = 0; i < 3; i++)
    {
        memset(self->allpass_buffer[i], 0, ((size_t)self->allpass_size + 2) * sizeof(asig_sample));
        self->allpass_in_count[i] = 0;
    }

    self->in_count = 0;
    self->xn1 = self->yn1 = 0;
}

asig_status asig_allpass_wg_set_input(asig_allpass_wg *self, const asig_stream *input)
{
    if (!source_is_valid(self, input))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_allpass_wg_set_freq(asig_allpass_wg *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = value;
    self->freq_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_allpass_wg_set_freq_stream(asig_allpass_wg *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !source_is_valid(self, source)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_allpass_wg_set_feed(asig_allpass_wg *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->feed = value;
    self->feed_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_allpass_wg_set_feed_stream(asig_allpass_wg *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !source_is_valid(self, source)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->feed_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_allpass_wg_set_detune(asig_allpass_wg *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->detune = value;
    self->detune_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_allpass_wg_set_detune_stream(asig_allpass_wg *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !source_is_valid(self, source)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->detune_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

void asig_allpass_wg_process(asig_allpass_wg *self)
{
    self->kernel(self);
    self->base.postprocess(&self->base);
}
