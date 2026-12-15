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

#include "switcher.h"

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

static asig_sample clip_voice(asig_switcher *self, asig_sample v)
{
    int chnls = self->chnls - 1;

    if (isnan(v) || v < 0.0)
    {
        return 0.0;
    }
    else if (v > chnls)
    {
        return chnls;
    }
    else
    {
        return v;
    }
}

static void splitter_i(asig_switcher *self)
{
    asig_sample inval, voice1, voice2;
    int j1, j, i;
    const asig_sample *in = self->input->data;
    asig_sample voice = clip_voice(self, self->voice);

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.samples[i + self->k1] = 0.0;
        self->base.samples[i + self->k2] = 0.0;
    }

    j1 = (int)voice;
    j = j1 + 1;

    if (j1 >= (self->chnls - 1))
    {
        j1--;
        j--;
    }

    self->k1 = j1 * self->base.bufsize;
    self->k2 = j * self->base.bufsize;

    voice = clip(voice - j1);
    voice1 = PAN_SQRT(1.0 - voice);
    voice2 = PAN_SQRT(voice);

    for (i = 0; i < self->base.bufsize; i++)
    {
        inval = in[i];
        self->base.samples[i + self->k1] = inval * voice1;
        self->base.samples[i + self->k2] = inval * voice2;
    }
}

static void splitter_a(asig_switcher *self)
{
    asig_sample inval, voice;
    int i, j, j1, len;
    const asig_sample *in = self->input->data;
    const asig_sample *avoice = self->voice_source->data;

    len = self->chnls * self->base.bufsize;

    for (i = 0; i < len; i++)
    {
        self->base.samples[i] = 0.0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        voice = clip_voice(self, avoice[i]);
        inval = in[i];

        j1 = (int)voice;
        j = j1 + 1;

        if (j1 >= (self->chnls - 1))
        {
            j1--;
            j--;
        }

        self->k1 = j1 * self->base.bufsize;
        self->k2 = j * self->base.bufsize;

        voice = clip(voice - j1);

        self->base.samples[i + self->k1] = inval * PAN_SQRT(1.0 - voice);
        self->base.samples[i + self->k2] = inval * PAN_SQRT(voice);
    }
}

static void select_process(asig_switcher *self)
{
    self->process = self->voice_source ? splitter_a : splitter_i;
}

static void process_callback(void *object)
{
    asig_switcher_process(object);
}

asig_status asig_switcher_init(
    asig_switcher *self,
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
    self->voice = 0;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_switcher_init_from_server(
    asig_switcher *self,
    const asig_server *server,
    const asig_stream *input,
    int outputs,
    const asig_allocator *allocator
)
{
    return asig_switcher_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        outputs,
        allocator
    );
}

void asig_switcher_process(asig_switcher *self)
{
    if (self->chnls == 1)
    {
        memcpy(self->base.samples, self->input->data, (size_t)self->base.bufsize * sizeof(asig_sample));
        return;
    }

    self->process(self);
}

asig_status asig_switcher_set_input(asig_switcher *self, const asig_stream *input)
{
    if (!self || !self->base.samples || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_switcher_set_voice(asig_switcher *self, double value, const asig_stream *source)
{
    if (!self || !self->base.samples || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->voice = value;
    self->voice_source = source;
    select_process(self);

    return ASIG_OK;
}

void asig_switcher_destroy(asig_switcher *self)
{
    if (!self)
    {
        return;
    }

    asig_multi_output_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}
