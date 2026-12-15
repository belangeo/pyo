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

#include "atone.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Build-selected mathematical operations preserve legacy sample precision. */
#ifdef ASIG_USE_DOUBLE
#define FILTER_EXP exp
#else
#define FILTER_EXP expf
#endif // ASIG_USE_DOUBLE

static void atone_filters_i(asig_atone *self)
{
    int i;
    const asig_sample *in = self->input->data;
    asig_sample fr = self->freq;

    if (fr != self->last_freq)
    {
        if (fr <= 0.1)
        {
            fr = 0.1;
        }
        else if (fr >= self->nyquist)
        {
            fr = self->nyquist;
        }

        self->last_freq = fr;
        self->c = FILTER_EXP(self->m_two_pi_over_sr * fr);
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->y1 = in[i] + (self->y1 - in[i]) * self->c;
        self->base.data[i] = in[i] - self->y1;
    }
}

static void atone_filters_a(asig_atone *self)
{
    int i;
    asig_sample freq;
    const asig_sample *in = self->input->data;
    const asig_sample *fr = self->freq_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        freq = fr[i];

        if (freq != self->last_freq)
        {
            if (freq <= 0.1)
            {
                freq = 0.1;
            }
            else if (freq >= self->nyquist)
            {
                freq = self->nyquist;
            }

            self->last_freq = freq;
            self->c = FILTER_EXP(self->m_two_pi_over_sr * freq);
        }

        self->y1 = in[i] + (self->y1 - in[i]) * self->c;
        self->base.data[i] = in[i] - self->y1;
    }
}

static void atone_select_mode(asig_atone *self)
{
    int procmode;
    procmode = (self->freq_stream != NULL);

    switch (procmode)
    {
        case 0:
            self->process = atone_filters_i;
            break;

        case 1:
            self->process = atone_filters_a;
            break;
    }

}

static void process_callback(void *object)
{
    asig_atone_process(object);
}

asig_status asig_atone_init(
    asig_atone *self,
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

    self->last_freq = -1.0;
    self->y1 = self->c = 0.0;
    self->nyquist = (asig_sample)self->base.sr * 0.49;
    self->m_two_pi_over_sr = -6.283185307179586476925286766559 / (asig_sample)self->base.sr;
    self->freq = 1000;
    self->input = input;
    atone_select_mode(self);

    return ASIG_OK;
}

asig_status asig_atone_init_from_server(
    asig_atone *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_atone_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_atone_destroy(asig_atone *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_atone_process(asig_atone *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_atone_set_input(asig_atone *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_atone_set_freq(asig_atone *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = value;
    self->freq_stream = source;
    atone_select_mode(self);

    return ASIG_OK;
}

