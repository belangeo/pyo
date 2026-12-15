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

#include "but_hp.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Build-selected mathematical operations preserve legacy sample precision. */
#ifdef ASIG_USE_DOUBLE
#define FILTER_SQRT sqrt
#define FILTER_TAN tan
#else
#define FILTER_SQRT sqrtf
#define FILTER_TAN tanf
#endif // ASIG_USE_DOUBLE

static void but_hp_filters_i(asig_but_hp *self)
{
    asig_sample val, c, c2;
    int i;
    const asig_sample *in = self->input->data;
    asig_sample fr = self->freq;

    if (fr != self->last_freq)
    {
        if (fr < 0.1)
        {
            fr = 0.1;
        }
        else if (fr >= self->nyquist)
        {
            fr = self->nyquist;
        }

        self->last_freq = fr;
        c = FILTER_TAN(self->pi_on_sr * fr);
        c2 = c * c;
        self->a0 = self->a2 = 1.0 / (1.0 + self->sqrt2 * c + c2);
        self->a1 = -2.0 * self->a0;
        self->b1 = 2.0 * self->a0 * (c2 - 1.0);
        self->b2 = self->a0 * (1.0 - self->sqrt2 * c + c2);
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

static void but_hp_filters_a(asig_but_hp *self)
{
    asig_sample val, fr, c, c2;
    int i;
    const asig_sample *in = self->input->data;
    const asig_sample *freq = self->freq_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        fr = freq[i];

        if (fr != self->last_freq)
        {
            if (fr < 0.1)
            {
                fr = 0.1;
            }
            else if (fr >= self->nyquist)
            {
                fr = self->nyquist;
            }

            self->last_freq = fr;
            c = FILTER_TAN(self->pi_on_sr * fr);
            c2 = c * c;
            self->a0 = self->a2 = 1.0 / (1.0 + self->sqrt2 * c + c2);
            self->a1 = -2.0 * self->a0;
            self->b1 = 2.0 * self->a0 * (c2 - 1.0);
            self->b2 = self->a0 * (1.0 - self->sqrt2 * c + c2);
        }

        val = self->a0 * in[i] + self->a1 * self->x1 + self->a2 * self->x2 - self->b1 * self->y1 - self->b2 * self->y2;
        self->x2 = self->x1;
        self->x1 = in[i];
        self->y2 = self->y1;
        self->base.data[i] = self->y1 = val;
    }
}

static void but_hp_select_mode(asig_but_hp *self)
{
    int procmode;
    procmode = (self->freq_stream != NULL);

    switch (procmode)
    {
        case 0:
            self->process = but_hp_filters_i;
            break;

        case 1:
            self->process = but_hp_filters_a;
            break;
    }

}

static void process_callback(void *object)
{
    asig_but_hp_process(object);
}

asig_status asig_but_hp_init(
    asig_but_hp *self,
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
    self->x1 = self->x2 = self->y1 = self->y2 = self->a0 = self->a1 = self->a2 = self->b1 = self->b2 = 0.0;
    self->nyquist = (asig_sample)self->base.sr * 0.49;
    self->pi_on_sr = 3.1415926535897932384626433832795 / (asig_sample)self->base.sr;
    self->sqrt2 = FILTER_SQRT(2.0);
    self->freq = 1000;
    self->input = input;
    but_hp_select_mode(self);

    return ASIG_OK;
}

asig_status asig_but_hp_init_from_server(
    asig_but_hp *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_but_hp_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_but_hp_destroy(asig_but_hp *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_but_hp_process(asig_but_hp *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_but_hp_set_input(asig_but_hp *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_but_hp_set_freq(asig_but_hp *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = value;
    self->freq_stream = source;
    but_hp_select_mode(self);

    return ASIG_OK;
}

