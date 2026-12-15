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

#include "balance.h"

#include <math.h>
#include <string.h>

/* Preserve the selected sample precision for the envelope exponential. */
#ifdef ASIG_USE_DOUBLE
#define BALANCE_EXP exp
#else
#define BALANCE_EXP expf
#endif // ASIG_USE_DOUBLE

static void balance_filters_i(asig_balance *self)
{
    asig_sample absin, freq;
    int i;
    const asig_sample *in = self->input->data;
    const asig_sample *in2 = self->input2->data;
    freq = self->freq;

    if (freq < 0.1)
    {
        freq = 0.1;
    }

    if (freq != self->last_freq)
    {
        self->factor = BALANCE_EXP(-1.0 / (self->base.sr / freq));
        self->last_freq = freq;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        absin = in[i];

        if (absin < 0.0)
        {
            absin = -absin;
        }

        self->follow1 = absin + self->factor * (self->follow1 - absin);

        if (self->follow1 < 0.001)
        {
            self->follow1 = 0.001;
        }

        absin = in2[i];

        if (absin < 0.0)
        {
            absin = -absin;
        }

        self->follow2 = absin + self->factor * (self->follow2 - absin);
        self->base.data[i] = in[i] * (self->follow2 / self->follow1);
    }
}

static void balance_filters_a(asig_balance *self)
{
    asig_sample absin, freq;
    int i;
    const asig_sample *in = self->input->data;
    const asig_sample *in2 = self->input2->data;
    const asig_sample *fr = self->freq_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        freq = fr[i];

        if (freq < 0.1)
        {
            freq = 0.1;
        }

        if (freq != self->last_freq)
        {
            self->factor = BALANCE_EXP(-1.0 / (self->base.sr / freq));
            self->last_freq = freq;
        }

        absin = in[i];

        if (absin < 0.0)
        {
            absin = -absin;
        }

        self->follow1 = absin + self->factor * (self->follow1 - absin);

        if (self->follow1 < 0.001)
        {
            self->follow1 = 0.001;
        }

        absin = in2[i];

        if (absin < 0.0)
        {
            absin = -absin;
        }

        self->follow2 = absin + self->factor * (self->follow2 - absin);
        self->base.data[i] = in[i] * (self->follow2 / self->follow1);
    }
}

static void select_kernel(asig_balance *self)
{
    self->kernel = self->freq_stream ? balance_filters_a : balance_filters_i;
}

static void process_callback(void *object)
{
    asig_balance_process(object);
}

asig_status asig_balance_init(
    asig_balance *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_stream *input2,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_stream_is_valid(input, frames) || !asig_stream_is_valid(input2, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input = input;
    self->input2 = input2;
    self->freq = 10;
    self->last_freq = -1;
    self->factor = .99;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_balance_init_from_server(
    asig_balance *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_stream *input2,
    const asig_allocator *allocator
)
{
    return asig_balance_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        input2,
        allocator
    );
}

void asig_balance_destroy(asig_balance *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_balance_set_input(asig_balance *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize) ||
        input->data == self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_balance_set_input2(asig_balance *self, const asig_stream *input2)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input2, self->base.bufsize) ||
        input2->data == self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input2 = input2;

    return ASIG_OK;
}

asig_status asig_balance_set_freq(asig_balance *self, double value)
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

asig_status asig_balance_set_freq_stream(asig_balance *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

void asig_balance_process(asig_balance *self)
{
    self->kernel(self);
    self->base.postprocess(&self->base);
}
