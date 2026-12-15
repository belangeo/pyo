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

#include "follower2.h"

#include <math.h>
#include <string.h>

#ifdef ASIG_USE_DOUBLE
/* Preserve the legacy sample-precision exponential. */
#define FOLLOWER_EXP exp
#else
/* Preserve the legacy sample-precision exponential. */
#define FOLLOWER_EXP expf
#endif // ASIG_USE_DOUBLE

static void asig_follower2_filters_ii(asig_follower2 *self)
{
    asig_sample absin, risetime, falltime;
    int i;

    const asig_sample *in = self->input->data;
    risetime = self->risetime;

    if (risetime <= 0.0)
    {
        risetime = 0.000001;
    }

    falltime = self->falltime;

    if (falltime <= 0.0)
    {
        falltime = 0.000001;
    }

    if (risetime != self->last_risetime)
    {
        self->rise_factor = FOLLOWER_EXP(self->minus_two_pi_over_sr / risetime);
        self->last_risetime = risetime;
    }

    if (falltime != self->last_falltime)
    {
        self->fall_factor = FOLLOWER_EXP(self->minus_two_pi_over_sr / falltime);
        self->last_falltime = falltime;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        absin = in[i];

        if (absin < 0.0)
        {
            absin = -absin;
        }

        if (self->follow < absin)
        {
            self->follow = self->base.data[i] = absin + self->rise_factor * (self->follow - absin);
        }

        else
        {
            self->follow = self->base.data[i] = absin + self->fall_factor * (self->follow - absin);
        }

    }
}

static void asig_follower2_filters_ai(asig_follower2 *self)
{
    asig_sample absin, risetime, falltime;
    int i;

    const asig_sample *in = self->input->data;
    const asig_sample *rise = self->risetime_stream->data;
    falltime = self->falltime;

    if (falltime <= 0.0)
    {
        falltime = 0.000001;
    }

    if (falltime != self->last_falltime)
    {
        self->fall_factor = FOLLOWER_EXP(self->minus_two_pi_over_sr / falltime);
        self->last_falltime = falltime;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        risetime = rise[i];

        if (risetime <= 0.0)
        {
            risetime = 0.000001;
        }

        if (risetime != self->last_risetime)
        {
            self->rise_factor = FOLLOWER_EXP(self->minus_two_pi_over_sr / risetime);
            self->last_risetime = risetime;
        }

        absin = in[i];

        if (absin < 0.0)
        {
            absin = -absin;
        }

        if (self->follow < absin)
        {
            self->follow = self->base.data[i] = absin + self->rise_factor * (self->follow - absin);
        }

        else
        {
            self->follow = self->base.data[i] = absin + self->fall_factor * (self->follow - absin);
        }

    }
}

static void asig_follower2_filters_ia(asig_follower2 *self)
{
    asig_sample absin, risetime, falltime;
    int i;

    const asig_sample *in = self->input->data;
    risetime = self->risetime;

    if (risetime <= 0.0)
    {
        risetime = 0.000001;
    }

    const asig_sample *fall = self->falltime_stream->data;

    if (risetime != self->last_risetime)
    {
        self->rise_factor = FOLLOWER_EXP(self->minus_two_pi_over_sr / risetime);
        self->last_risetime = risetime;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        falltime = fall[i];

        if (falltime <= 0.0)
        {
            falltime = 0.000001;
        }

        if (falltime != self->last_falltime)
        {
            self->fall_factor = FOLLOWER_EXP(self->minus_two_pi_over_sr / falltime);
            self->last_falltime = falltime;
        }

        absin = in[i];

        if (absin < 0.0)
        {
            absin = -absin;
        }

        if (self->follow < absin)
        {
            self->follow = self->base.data[i] = absin + self->rise_factor * (self->follow - absin);
        }

        else
        {
            self->follow = self->base.data[i] = absin + self->fall_factor * (self->follow - absin);
        }

    }
}

static void asig_follower2_filters_aa(asig_follower2 *self)
{
    asig_sample absin, risetime, falltime;
    int i;

    const asig_sample *in = self->input->data;
    const asig_sample *rise = self->risetime_stream->data;
    const asig_sample *fall = self->falltime_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        risetime = rise[i];

        if (risetime <= 0.0)
        {
            risetime = 0.000001;
        }

        if (risetime != self->last_risetime)
        {
            self->rise_factor = FOLLOWER_EXP(self->minus_two_pi_over_sr / risetime);
            self->last_risetime = risetime;
        }

        falltime = fall[i];

        if (falltime <= 0.0)
        {
            falltime = 0.000001;
        }

        if (falltime != self->last_falltime)
        {
            self->fall_factor = FOLLOWER_EXP(self->minus_two_pi_over_sr / falltime);
            self->last_falltime = falltime;
        }

        absin = in[i];

        if (absin < 0.0)
        {
            absin = -absin;
        }

        if (self->follow < absin)
        {
            self->follow = self->base.data[i] = absin + self->rise_factor * (self->follow - absin);
        }

        else
        {
            self->follow = self->base.data[i] = absin + self->fall_factor * (self->follow - absin);
        }

    }
}

static void select_kernel(asig_follower2 *self)
{
    if (self->risetime_stream)
    {
        self->kernel = self->falltime_stream ? asig_follower2_filters_aa : asig_follower2_filters_ai;
    }
    else
    {
        self->kernel = self->falltime_stream ? asig_follower2_filters_ia : asig_follower2_filters_ii;
    }
}

static void process_callback(void *object)
{
    asig_follower2_process(object);
}

asig_status asig_follower2_init(
    asig_follower2 *self,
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
    self->risetime = 0.01;
    self->falltime = 0.1;
    self->last_risetime = self->last_falltime = -1;
    self->rise_factor = self->fall_factor = 0.99;
    self->minus_two_pi_over_sr = -(2 * 3.14159265358979323846) / self->base.sr;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_follower2_init_from_server(
    asig_follower2 *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_follower2_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_follower2_destroy(asig_follower2 *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_follower2_set_input(asig_follower2 *self, const asig_stream *input)
{
    if (!self || !asig_stream_is_valid(input, self->base.bufsize) || input->data == self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

void asig_follower2_set_risetime(asig_follower2 *self, double value)
{
    self->risetime = value;
    self->risetime_stream = NULL;
    select_kernel(self);
}

void asig_follower2_set_risetime_stream(asig_follower2 *self, const asig_stream *source)
{
    self->risetime_stream = source;
    select_kernel(self);
}

void asig_follower2_set_falltime(asig_follower2 *self, double value)
{
    self->falltime = value;
    self->falltime_stream = NULL;
    select_kernel(self);
}

void asig_follower2_set_falltime_stream(asig_follower2 *self, const asig_stream *source)
{
    self->falltime_stream = source;
    select_kernel(self);
}

void asig_follower2_process(asig_follower2 *self)
{
    self->kernel(self);
    self->base.postprocess(&self->base);
}
