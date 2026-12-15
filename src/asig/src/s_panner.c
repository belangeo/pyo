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

#include "s_panner.h"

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

static void splitter_thru(asig_s_panner *self)
{
    int i;
    const asig_sample *in = self->input->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.samples[i] = in[i];
    }
}

static void splitter_st_i(asig_s_panner *self)
{
    int i;
    asig_sample inval;
    const asig_sample *in = self->input->data;

    asig_sample pan = clip(self->pan);

    for (i = 0; i < self->base.bufsize; i++)
    {
        inval = in[i];
        self->base.samples[i] = inval * PAN_SQRT(1.0 - pan);
        self->base.samples[i + self->base.bufsize] = inval * PAN_SQRT(pan);
    }
}

static void splitter_st_a(asig_s_panner *self)
{
    int i;
    asig_sample inval, panval;
    const asig_sample *in = self->input->data;

    const asig_sample *pan = self->pan_source->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        inval = in[i];
        panval = clip(pan[i]);
        self->base.samples[i] = inval * PAN_SQRT(1.0 - panval);
        self->base.samples[i + self->base.bufsize] = inval * PAN_SQRT(panval);
    }
}

static void splitter_i(asig_s_panner *self)
{
    asig_sample inval, min, pan1, pan2;
    int j, i;
    const asig_sample *in = self->input->data;
    asig_sample pan = isnan(self->pan) ? 0 : self->pan;
    asig_sample fchnls = (asig_sample)self->chnls;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.samples[i + self->k1] = 0.0;
        self->base.samples[i + self->k2] = 0.0;
    }

    min = 0;
    self->k1 = 0;
    self->k2 = self->base.bufsize;

    for (j = self->chnls; j > 0; j--)
    {
        int j1 = j - 1;
        min = j1 / fchnls;

        if (pan > min)
        {
            self->k1 = j1 * self->base.bufsize;

            if (j == self->chnls)
            {
                self->k2 = 0;
            }
            else
            {
                self->k2 = j * self->base.bufsize;
            }

            break;
        }
    }

    pan = clip((pan - min) * self->chnls);
    pan1 = PAN_SQRT(1.0 - pan);
    pan2 = PAN_SQRT(pan);

    for (i = 0; i < self->base.bufsize; i++)
    {
        inval = in[i];
        self->base.samples[i + self->k1] = inval * pan1;
        self->base.samples[i + self->k2] = inval * pan2;
    }
}

static void splitter_a(asig_s_panner *self)
{
    asig_sample inval, min, pan;
    int i, j, j1, len;
    const asig_sample *in = self->input->data;
    const asig_sample *apan = self->pan_source->data;
    asig_sample fchnls = (asig_sample)self->chnls;

    len = self->chnls * self->base.bufsize;

    for (i = 0; i < len; i++)
    {
        self->base.samples[i] = 0.0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        pan = isnan(apan[i]) ? 0 : apan[i];
        inval = in[i];
        min = 0;
        self->k1 = 0;
        self->k2 = self->base.bufsize;

        for (j = self->chnls; j > 0; j--)
        {
            j1 = j - 1;
            min = j1 / fchnls;

            if (pan > min)
            {
                self->k1 = j1 * self->base.bufsize;

                if (j == self->chnls)
                {
                    self->k2 = 0;
                }
                else
                {
                    self->k2 = j * self->base.bufsize;
                }

                break;
            }
        }

        pan = clip((pan - min) * self->chnls);
        self->base.samples[i + self->k1] = inval * PAN_SQRT(1.0 - pan);
        self->base.samples[i + self->k2] = inval * PAN_SQRT(pan);
    }
}

static void select_process(asig_s_panner *self)
{
    if (self->chnls == 1)
    {
        self->process = splitter_thru;
    }
    else if (self->chnls == 2)
    {
        self->process = self->pan_source ? splitter_st_a : splitter_st_i;
    }
    else
    {
        self->process = self->pan_source ? splitter_a : splitter_i;
    }
}

static void process_callback(void *object)
{
    asig_s_panner_process(object);
}

asig_status asig_s_panner_init(
    asig_s_panner *self,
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
    select_process(self);

    return ASIG_OK;
}

asig_status asig_s_panner_init_from_server(
    asig_s_panner *self,
    const asig_server *server,
    const asig_stream *input,
    int outputs,
    const asig_allocator *allocator
)
{
    return asig_s_panner_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        outputs,
        allocator
    );
}

void asig_s_panner_process(asig_s_panner *self)
{
    self->process(self);
}

asig_status asig_s_panner_set_input(asig_s_panner *self, const asig_stream *input)
{
    if (!self || !self->base.samples || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_s_panner_set_pan(asig_s_panner *self, double value, const asig_stream *source)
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

void asig_s_panner_destroy(asig_s_panner *self)
{
    if (!self)
    {
        return;
    }

    asig_multi_output_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}
