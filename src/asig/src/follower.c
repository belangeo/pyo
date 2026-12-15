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

#include "follower.h"

#include <math.h>
#include <string.h>

#ifdef ASIG_USE_DOUBLE
/* Preserve the legacy sample-precision exponential. */
#define FOLLOWER_EXP exp
#else
/* Preserve the legacy sample-precision exponential. */
#define FOLLOWER_EXP expf
#endif // ASIG_USE_DOUBLE

static void asig_follower_filters_i(asig_follower *self)
{
    asig_sample absin, freq;
    int i;

    const asig_sample *in = self->input->data;
    freq = self->freq;

    if (freq != self->last_freq)
    {
        if (freq < 0)
        {
            freq = 0.0;
        }

        self->factor = FOLLOWER_EXP(-(2 * 3.14159265358979323846) * freq / self->base.sr);
        self->last_freq = freq;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        absin = in[i];

        if (absin < 0.0)
        {
            absin = -absin;
        }

        self->follow = self->base.data[i] = absin + self->factor * (self->follow - absin);
    }
}

static void asig_follower_filters_a(asig_follower *self)
{
    asig_sample freq, absin;
    int i;

    const asig_sample *in = self->input->data;
    const asig_sample *fr = self->freq_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        freq = fr[i];

        if (freq != self->last_freq)
        {
            if (freq < 0)
            {
                freq = 0.0;
            }

            self->factor = FOLLOWER_EXP(-(2 * 3.14159265358979323846) * freq / self->base.sr);
            self->last_freq = freq;
        }

        absin = in[i];

        if (absin < 0.0)
        {
            absin = -absin;
        }

        self->follow = self->base.data[i] = absin + self->factor * (self->follow - absin);
    }
}

static void select_kernel(asig_follower *self)
{
    self->kernel = self->freq_stream ? asig_follower_filters_a : asig_follower_filters_i;
}

static void process_callback(void *object)
{
    asig_follower_process(object);
}

asig_status asig_follower_init(
    asig_follower *self,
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

    memset(self, 0, sizeof(*self));
    if (!asig_stream_is_valid(input, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, allocator, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input = input;
    self->freq = 20;
    self->last_freq = -1;
    self->factor = 0.99;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_follower_init_from_server(
    asig_follower *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_follower_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_follower_destroy(asig_follower *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_follower_set_input(asig_follower *self, const asig_stream *input)
{
    if (!self || !asig_stream_is_valid(input, self->base.bufsize) || input->data == self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

void asig_follower_set_freq(asig_follower *self, double value)
{
    self->freq = value;
    self->freq_stream = NULL;
    select_kernel(self);
}

void asig_follower_set_freq_stream(asig_follower *self, const asig_stream *source)
{
    self->freq_stream = source;
    select_kernel(self);
}

void asig_follower_process(asig_follower *self)
{
    self->kernel(self);
    self->base.postprocess(&self->base);
}
