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

#include "waveguide.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Preserve the original sample-precision power operation. */
#ifdef ASIG_USE_DOUBLE
#define WAVEGUIDE_POW pow
#else
#define WAVEGUIDE_POW powf
#endif // ASIG_USE_DOUBLE

static void process_ii(asig_waveguide *self)
{
    asig_sample val, x, y, sampdel, frac, feed, tmp;
    int i, ind, isamp;

    asig_sample fr = self->freq;
    asig_sample dur = self->dur;
    const asig_sample *in = self->input->data;

    if (isnan(fr))
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));

        return;
    }

    /* Check boundaries */
    if (fr < self->min_freq)
    {
        fr = self->min_freq;
    }
    else if (fr >= self->nyquist)
    {
        fr = self->nyquist;
    }

    if (dur <= 0)
    {
        dur = 0.1;
    }


    sampdel = self->last_samp_del;
    feed = self->last_feed;

    /* lagrange coeffs and feedback coeff */
    if (fr != self->last_freq)
    {
        self->last_freq = fr;
        sampdel = self->base.sr / fr - 0.5;
        self->last_samp_del = sampdel;
        isamp = (int)sampdel;
        frac = sampdel - isamp;
        self->coeffs[0] = (frac - 1) * (frac - 2) * (frac - 3) * (frac - 4) / 24.0;
        self->coeffs[1] = -frac * (frac - 2) * (frac - 3) * (frac - 4) / 6.0;
        self->coeffs[2] = frac * (frac - 1) * (frac - 3) * (frac - 4) / 4.0;
        self->coeffs[3] = -frac * (frac - 1) * (frac - 2) * (frac - 4) / 6.0;
        self->coeffs[4] = frac * (frac - 1) * (frac - 2) * (frac - 3) / 24.0;

        self->last_dur = dur;
        feed = WAVEGUIDE_POW(100, -1.0 / (fr * dur));
        self->last_feed = feed;
    }
    else if (dur != self->last_dur)
    {
        self->last_dur = dur;
        feed = WAVEGUIDE_POW(100, -1.0 / (fr * dur));
        self->last_feed = feed;
    }

    /* pick a new value in th delay line */
    isamp = (int)sampdel;

    for (i = 0; i < self->base.bufsize; i++)
    {
        ind = self->in_count - isamp;

        if (ind < 0)
        {
            ind += self->size;
        }

        val = self->buffer[ind];

        /* simple lowpass filtering */
        tmp = val;
        val = (val + self->lpsamp) * 0.5;
        self->lpsamp = tmp;

        /* lagrange filtering */
        x = (val * self->coeffs[0]) + (self->lagrange[0] * self->coeffs[1]) + (self->lagrange[1] * self->coeffs[2]) +
            (self->lagrange[2] * self->coeffs[3]) + (self->lagrange[3] * self->coeffs[4]);
        self->lagrange[3] = self->lagrange[2];
        self->lagrange[2] = self->lagrange[1];
        self->lagrange[1] = self->lagrange[0];
        self->lagrange[0] = val;

        /* DC filtering */
        y = x - self->xn1 + 0.995 * self->yn1;
        self->xn1 = x;
        self->yn1 = y;

        self->base.data[i] = y;

        /* write current value in the delay line */
        self->buffer[self->in_count] = in[i] + (x * feed);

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

static void process_ai(asig_waveguide *self)
{
    asig_sample val, x, y, sampdel, frac, feed, freq, tmp;
    int i, ind, isamp;

    const asig_sample *fr = self->freq_stream->data;
    asig_sample dur = self->dur;
    const asig_sample *in = self->input->data;

    /* Check dur boundary */
    if (dur <= 0)
    {
        dur = 0.1;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (isnan(fr[i]))
        {
            self->base.data[i] = 0;
            continue;
        }

        freq = fr[i];

        /* Check frequency boundary */
        if (freq < self->min_freq)
        {
            freq = self->min_freq;
        }
        else if (freq >= self->nyquist)
        {
            freq = self->nyquist;
        }

        sampdel = self->last_samp_del;
        feed = self->last_feed;

        /* lagrange coeffs and feedback coeff */
        if (freq != self->last_freq)
        {
            self->last_freq = freq;
            sampdel = self->base.sr / freq - 0.5;
            self->last_samp_del = sampdel;
            isamp = (int)sampdel;
            frac = sampdel - isamp;
            self->coeffs[0] = (frac - 1) * (frac - 2) * (frac - 3) * (frac - 4) / 24.0;
            self->coeffs[1] = -frac * (frac - 2) * (frac - 3) * (frac - 4) / 6.0;
            self->coeffs[2] = frac * (frac - 1) * (frac - 3) * (frac - 4) / 4.0;
            self->coeffs[3] = -frac * (frac - 1) * (frac - 2) * (frac - 4) / 6.0;
            self->coeffs[4] = frac * (frac - 1) * (frac - 2) * (frac - 3) / 24.0;

            self->last_dur = dur;
            feed = WAVEGUIDE_POW(100, -1.0 / (freq * dur));
            self->last_feed = feed;
        }
        else if (dur != self->last_dur)
        {
            self->last_dur = dur;
            feed = WAVEGUIDE_POW(100, -1.0 / (freq * dur));
            self->last_feed = feed;
        }

        /* pick a new value in th delay line */
        isamp = (int)sampdel;

        ind = self->in_count - isamp;

        if (ind < 0)
        {
            ind += self->size;
        }

        val = self->buffer[ind];

        /* simple lowpass filtering */
        tmp = val;
        val = (val + self->lpsamp) * 0.5;
        self->lpsamp = tmp;

        /* lagrange filtering */
        x = (val * self->coeffs[0]) + (self->lagrange[0] * self->coeffs[1]) + (self->lagrange[1] * self->coeffs[2]) +
            (self->lagrange[2] * self->coeffs[3]) + (self->lagrange[3] * self->coeffs[4]);
        self->lagrange[3] = self->lagrange[2];
        self->lagrange[2] = self->lagrange[1];
        self->lagrange[1] = self->lagrange[0];
        self->lagrange[0] = val;

        /* DC filtering */
        y = x - self->xn1 + 0.995 * self->yn1;
        self->xn1 = x;
        self->yn1 = y;

        self->base.data[i] = y;

        /* write current value in the delay line */
        self->buffer[self->in_count] = in[i] + (x * feed);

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


static void process_ia(asig_waveguide *self)
{
    asig_sample val, x, y, sampdel, frac, feed, dur, tmp;
    int i, ind, isamp;

    asig_sample fr = self->freq;
    const asig_sample *du = self->dur_stream->data;
    const asig_sample *in = self->input->data;

    if (isnan(fr))
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));

        return;
    }

    /* Check boundaries */
    if (fr < self->min_freq)
    {
        fr = self->min_freq;
    }
    else if (fr >= self->nyquist)
    {
        fr = self->nyquist;
    }

    sampdel = self->last_samp_del;

    /* lagrange coeffs and feedback coeff */
    if (fr != self->last_freq)
    {
        self->last_freq = fr;
        sampdel = self->base.sr / fr - 0.5;
        self->last_samp_del = sampdel;
        isamp = (int)sampdel;
        frac = sampdel - isamp;
        self->coeffs[0] = (frac - 1) * (frac - 2) * (frac - 3) * (frac - 4) / 24.0;
        self->coeffs[1] = -frac * (frac - 2) * (frac - 3) * (frac - 4) / 6.0;
        self->coeffs[2] = frac * (frac - 1) * (frac - 3) * (frac - 4) / 4.0;
        self->coeffs[3] = -frac * (frac - 1) * (frac - 2) * (frac - 4) / 6.0;
        self->coeffs[4] = frac * (frac - 1) * (frac - 2) * (frac - 3) / 24.0;
    }

    /* pick a new value in th delay line */
    isamp = (int)sampdel;

    for (i = 0; i < self->base.bufsize; i++)
    {
        feed = self->last_feed;
        dur = du[i];

        if (dur <= 0)
        {
            dur = 0.1;
        }

        if (dur != self->last_dur)
        {
            self->last_dur = dur;
            feed = WAVEGUIDE_POW(100, -1.0 / (fr * dur));
            self->last_feed = feed;
        }

        ind = self->in_count - isamp;

        if (ind < 0)
        {
            ind += self->size;
        }

        val = self->buffer[ind];

        /* simple lowpass filtering */
        tmp = val;
        val = (val + self->lpsamp) * 0.5;
        self->lpsamp = tmp;

        /* lagrange filtering */
        x = (val * self->coeffs[0]) + (self->lagrange[0] * self->coeffs[1]) + (self->lagrange[1] * self->coeffs[2]) +
            (self->lagrange[2] * self->coeffs[3]) + (self->lagrange[3] * self->coeffs[4]);
        self->lagrange[3] = self->lagrange[2];
        self->lagrange[2] = self->lagrange[1];
        self->lagrange[1] = self->lagrange[0];
        self->lagrange[0] = val;

        /* DC filtering */
        y = x - self->xn1 + 0.995 * self->yn1;
        self->xn1 = x;
        self->yn1 = y;

        self->base.data[i] = y;

        /* write current value in the delay line */
        self->buffer[self->in_count] = in[i] + (x * feed);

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


static void process_aa(asig_waveguide *self)
{
    asig_sample val, x, y, sampdel, frac, feed, freq, dur, tmp;
    int i, ind, isamp;

    const asig_sample *fr = self->freq_stream->data;
    const asig_sample *du = self->dur_stream->data;
    const asig_sample *in = self->input->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (isnan(fr[i]))
        {
            self->base.data[i] = 0;
            continue;
        }

        freq = fr[i];
        dur = du[i];

        /* Check boundaries */
        if (freq < self->min_freq)
        {
            freq = self->min_freq;
        }
        else if (freq >= self->nyquist)
        {
            freq = self->nyquist;
        }

        if (dur <= 0)
        {
            dur = 0.1;
        }

        sampdel = self->last_samp_del;
        feed = self->last_feed;

        /* lagrange coeffs and feedback coeff */
        if (freq != self->last_freq)
        {
            self->last_freq = freq;
            sampdel = self->base.sr / freq - 0.5;
            self->last_samp_del = sampdel;
            isamp = (int)sampdel;
            frac = sampdel - isamp;
            self->coeffs[0] = (frac - 1) * (frac - 2) * (frac - 3) * (frac - 4) / 24.0;
            self->coeffs[1] = -frac * (frac - 2) * (frac - 3) * (frac - 4) / 6.0;
            self->coeffs[2] = frac * (frac - 1) * (frac - 3) * (frac - 4) / 4.0;
            self->coeffs[3] = -frac * (frac - 1) * (frac - 2) * (frac - 4) / 6.0;
            self->coeffs[4] = frac * (frac - 1) * (frac - 2) * (frac - 3) / 24.0;

            self->last_dur = dur;
            feed = WAVEGUIDE_POW(100, -1.0 / (freq * dur));
            self->last_feed = feed;
        }
        else if (dur != self->last_dur)
        {
            self->last_dur = dur;
            feed = WAVEGUIDE_POW(100, -1.0 / (freq * dur));
            self->last_feed = feed;
        }

        /* pick a new value in th delay line */
        isamp = (int)sampdel;

        ind = self->in_count - isamp;

        if (ind < 0)
        {
            ind += self->size;
        }

        val = self->buffer[ind];

        /* simple lowpass filtering */
        tmp = val;
        val = (val + self->lpsamp) * 0.5;
        self->lpsamp = tmp;

        /* lagrange filtering */
        x = (val * self->coeffs[0]) + (self->lagrange[0] * self->coeffs[1]) + (self->lagrange[1] * self->coeffs[2]) +
            (self->lagrange[2] * self->coeffs[3]) + (self->lagrange[3] * self->coeffs[4]);
        self->lagrange[3] = self->lagrange[2];
        self->lagrange[2] = self->lagrange[1];
        self->lagrange[1] = self->lagrange[0];
        self->lagrange[0] = val;

        /* DC filtering */
        y = x - self->xn1 + 0.995 * self->yn1;
        self->xn1 = x;
        self->yn1 = y;

        self->base.data[i] = y;

        /* write current value in the delay line */
        self->buffer[self->in_count] = in[i] + (x * feed);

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

static void select_kernel(asig_waveguide *self)
{
    /* Index by frequency and decay control scalar/audio modes. */
    static void (*const kernels[2][2])(asig_waveguide *) = {
        {process_ii, process_ia},
        {process_ai, process_aa}
    };
    self->kernel = kernels[self->freq_stream != NULL][self->dur_stream != NULL];
}

static void waveguide_callback(void *object)
{
    asig_waveguide_process(object);
}

asig_status asig_waveguide_init(
    asig_waveguide *self,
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
    if (!asig_allocator_is_valid(&selected) || !asig_stream_is_valid(input, frames) ||
        !asig_sample_rate_is_valid(sample_rate) || !isfinite(min_freq))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_sample narrowed_min_freq = min_freq;
    asig_sample nyquist = (asig_sample)sample_rate * 0.45;
    if (!isfinite(narrowed_min_freq) || narrowed_min_freq <= 0 || !isfinite(nyquist) || nyquist <= 0)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    double ring_length = 1.0 / narrowed_min_freq * sample_rate + 0.5;
    asig_sample longest_delay = sample_rate / (narrowed_min_freq < nyquist ? narrowed_min_freq : nyquist) - 0.5;
    if (!isfinite(ring_length) || ring_length < 1 || ring_length > INT_MAX ||
        !isfinite(longest_delay) || longest_delay < 0 || (double)longest_delay > INT_MAX)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    long size = (long)ring_length;
    if ((size_t)size + 1 > SIZE_MAX / sizeof(asig_sample) || (int)longest_delay > size)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, waveguide_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->buffer = selected.alloc(selected.context, ((size_t)size + 1) * sizeof(asig_sample));
    if (!self->buffer)
    {
        asig_waveguide_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->buffer, 0, ((size_t)size + 1) * sizeof(asig_sample));
    self->size = size;
    self->input = input;
    self->min_freq = narrowed_min_freq;
    self->nyquist = nyquist;
    self->freq = 100;
    self->dur = 0.99;
    self->last_freq = -1;
    self->last_samp_del = -1;
    self->last_dur = -1;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_waveguide_init_from_server(
    asig_waveguide *self,
    const asig_server *server,
    const asig_stream *input,
    double min_freq,
    const asig_allocator *allocator
)
{
    return asig_waveguide_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        min_freq,
        allocator
    );
}

void asig_waveguide_process(asig_waveguide *self)
{
    self->kernel(self);
    self->base.postprocess(&self->base);
}

void asig_waveguide_reset(asig_waveguide *self)
{
    if (!self || !self->buffer)
    {
        return;
    }

    memset(self->buffer, 0, ((size_t)self->size + 1) * sizeof(asig_sample));
    memset(self->lagrange, 0, sizeof(self->lagrange));
    self->lpsamp = 0;
    self->xn1 = 0;
    self->yn1 = 0;
}

void asig_waveguide_destroy(asig_waveguide *self)
{
    if (!self)
    {
        return;
    }

    if (self->buffer)
    {
        self->base.allocator.free(self->base.allocator.context, self->buffer);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_waveguide_set_input(asig_waveguide *self, const asig_stream *input)
{
    if (!self || !asig_stream_is_valid(input, self->base.bufsize) || input->data == self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_waveguide_set_freq(asig_waveguide *self, double value)
{
    if (!self || isnan(value))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = value;
    self->freq_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_waveguide_set_freq_stream(asig_waveguide *self, const asig_stream *source)
{
    if (!self || (source &&
        (!asig_stream_is_valid(source, self->base.bufsize) || source->data == self->base.data)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_waveguide_set_dur(asig_waveguide *self, double value)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->dur = value;
    self->dur_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_waveguide_set_dur_stream(asig_waveguide *self, const asig_stream *source)
{
    if (!self || (source &&
        (!asig_stream_is_valid(source, self->base.bufsize) || source->data == self->base.data)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->dur_stream = source;
    select_kernel(self);

    return ASIG_OK;
}
