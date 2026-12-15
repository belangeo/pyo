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

#include "panner.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Precision-selected original gain functions and angular constants. */
#ifdef ASIG_USE_DOUBLE
#define PAN_SQRT sqrt
#define PAN_SIN sin
#define PAN_COS cos
#define PAN_POW pow
#else
#define PAN_SQRT sqrtf
#define PAN_SIN sinf
#define PAN_COS cosf
#define PAN_POW powf
#endif // ASIG_USE_DOUBLE

/* Original angular constants, evaluated at the original conversion points. */
#define PAN_PI 3.1415926535897932384626433832795
#define PAN_TWO_PI 6.283185307179586476925286766559

static asig_sample clip(asig_sample value)
{
    if (!isfinite(value) || value < 0)
    {
        return 0;
    }
    else if (value > 1)
    {
        return 1;
    }

    return value;
}

static void splitter_thru(asig_panner *self)
{
    int i;
    const asig_sample *in = self->input->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.samples[i] = in[i];
    }
}

static void splitter_st_i(asig_panner *self)
{
    int i;
    asig_sample inval, pi_over_two = PAN_PI / 2.0;
    const asig_sample *in = self->input->data;

    asig_sample pan = self->pan;
    pan = clip(pan) * pi_over_two;

    for (i = 0; i < self->base.bufsize; i++)
    {
        inval = in[i];
        self->base.samples[i] = inval * PAN_COS(pan);
        self->base.samples[i + self->base.bufsize] = inval * PAN_SIN(pan);
    }
}

static void splitter_st_a(asig_panner *self)
{
    int i;
    asig_sample inval, panval, pi_over_two = PAN_PI / 2.0;
    const asig_sample *in = self->input->data;

    const asig_sample *pan = self->pan_source->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        inval = in[i];
        panval = clip(pan[i]) * pi_over_two;
        self->base.samples[i] = inval * PAN_COS(panval);
        self->base.samples[i + self->base.bufsize] = inval * PAN_SIN(panval);
    }
}

static void splitter_ii(asig_panner *self)
{
    asig_sample val, inval, phase, sprd;
    int j, i;
    const asig_sample *in = self->input->data;

    asig_sample pan = self->pan;
    asig_sample spd = self->spread;

    pan = clip(pan);
    spd = clip(spd);

    sprd = 20.0 - (PAN_SQRT(spd) * 20.0) + 0.1;

    for (i = 0; i < self->base.bufsize; i++)
    {
        inval = in[i];

        for (j = 0; j < self->chnls; j++)
        {
            phase = j / (asig_sample)self->chnls;
            val = inval * PAN_POW(PAN_COS((pan - phase) * PAN_TWO_PI) * 0.5 + 0.5, sprd);
            self->base.samples[i + j * self->base.bufsize] = val;
        }
    }
}

static void splitter_ai(asig_panner *self)
{
    asig_sample val, inval, phase, sprd;
    int j, i;
    const asig_sample *in = self->input->data;

    const asig_sample *pan = self->pan_source->data;
    asig_sample spd = self->spread;

    spd = clip(spd);

    sprd = 20.0 - (PAN_SQRT(spd) * 20.0) + 0.1;

    for (i = 0; i < self->base.bufsize; i++)
    {
        inval = in[i];

        for (j = 0; j < self->chnls; j++)
        {
            phase = j / (asig_sample)self->chnls;
            val = inval * PAN_POW(PAN_COS((clip(pan[i]) - phase) * PAN_TWO_PI) * 0.5 + 0.5, sprd);
            self->base.samples[i + j * self->base.bufsize] = val;
        }
    }
}

static void splitter_ia(asig_panner *self)
{
    asig_sample val, inval, phase, spdval, sprd;
    int j, i;
    const asig_sample *in = self->input->data;

    asig_sample pan = self->pan;
    const asig_sample *spd = self->spread_source->data;

    pan = clip(pan);

    for (i = 0; i < self->base.bufsize; i++)
    {
        inval = in[i];
        spdval = clip(spd[i]);
        sprd = 20.0 - (PAN_SQRT(spdval) * 20.0) + 0.1;

        for (j = 0; j < self->chnls; j++)
        {
            phase = j / (asig_sample)self->chnls;
            val = inval * PAN_POW(PAN_COS((pan - phase) * PAN_TWO_PI) * 0.5 + 0.5, sprd);
            self->base.samples[i + j * self->base.bufsize] = val;
        }
    }
}

static void splitter_aa(asig_panner *self)
{
    asig_sample val, inval, phase, spdval, sprd;
    int j, i;
    const asig_sample *in = self->input->data;

    const asig_sample *pan = self->pan_source->data;
    const asig_sample *spd = self->spread_source->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        inval = in[i];
        spdval = clip(spd[i]);
        sprd = 20.0 - (PAN_SQRT(spdval) * 20.0) + 0.1;

        for (j = 0; j < self->chnls; j++)
        {
            phase = j / (asig_sample)self->chnls;
            val = inval * PAN_POW(PAN_COS((clip(pan[i]) - phase) * PAN_TWO_PI) * 0.5 + 0.5, sprd);
            self->base.samples[i + j * self->base.bufsize] = val;
        }
    }
}

static void select_process(asig_panner *self)
{
    if (self->chnls == 1)
    {
        self->process = splitter_thru;
    }
    else if (self->chnls == 2)
    {
        self->process = self->pan_source ? splitter_st_a : splitter_st_i;
    }
    else if (self->pan_source)
    {
        self->process = self->spread_source ? splitter_aa : splitter_ai;
    }
    else
    {
        self->process = self->spread_source ? splitter_ia : splitter_ii;
    }
}

static void process_callback(void *object)
{
    asig_panner_process(object);
}

asig_status asig_panner_init(
    asig_panner *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int outputs,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_stream_is_valid(input, frames) || outputs < 1 || frames <= 0 || outputs > INT_MAX / frames)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_multi_output_init(
        &self->base,
        sample_rate,
        frames,
        (size_t)outputs,
        &selected,
        process_callback,
        self
    );
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input = input;
    self->chnls = outputs;
    self->k2 = outputs > 1 ? frames : 0;
    self->pan = .5;
    self->spread = .5;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_panner_init_from_server(
    asig_panner *self,
    const asig_server *server,
    const asig_stream *input,
    int outputs,
    const asig_allocator *allocator
)
{
    return asig_panner_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        outputs,
        allocator
    );
}

void asig_panner_process(asig_panner *self)
{
    self->process(self);
}

asig_status asig_panner_set_input(asig_panner *self, const asig_stream *input)
{
    if (!self || !self->base.samples || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_panner_set_pan(asig_panner *self, double value, const asig_stream *source)
{
    if (!self || !self->base.samples || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->pan = value;
    self->pan_source = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_panner_set_spread(asig_panner *self, double value, const asig_stream *source)
{
    if (!self || !self->base.samples || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->spread = value;
    self->spread_source = source;
    select_process(self);

    return ASIG_OK;
}

void asig_panner_destroy(asig_panner *self)
{
    if (!self)
    {
        return;
    }

    asig_multi_output_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}
