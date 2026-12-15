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

#include "disto.h"

#include <math.h>
#include <string.h>

/* Preserve original sample-precision absolute value operations. */
#ifdef ASIG_USE_DOUBLE
#define DISTO_FABS fabs
#else
#define DISTO_FABS fabsf
#endif // ASIG_USE_DOUBLE

static void transform_ii(asig_disto *self)
{
    int i;
    asig_sample val;
    const asig_sample *in = self->input->data;
    asig_sample drv = self->drive;
    asig_sample slp = self->slope;

    drv = (drv < 0.0) ? 0.0 : (drv > 0.998) ? 0.998 : drv;
    drv = (2.0 * drv) / (1 - drv);
    slp = (slp < 0.0) ? 0.0 : (slp > 0.999) ? 0.999 : slp;

    for (i = 0; i < self->base.bufsize; i++)
    {
        val = (1 + drv) * in[i] / (1 + drv * DISTO_FABS(in[i]));
        self->base.data[i] = self->y1 = val + (self->y1 - val) * slp;
    }
}

static void transform_ai(asig_disto *self)
{
    int i;
    asig_sample val, drv;
    const asig_sample *in = self->input->data;
    const asig_sample *drive = self->drive_stream->data;
    asig_sample slp = self->slope;
    slp = (slp < 0.0) ? 0.0 : (slp > 0.999) ? 0.999 : slp;

    for (i = 0; i < self->base.bufsize; i++)
    {
        drv = drive[i];
        drv = (drv < 0.0) ? 0.0 : (drv > 0.998) ? 0.998 : drv;
        drv = (2.0 * drv) / (1 - drv);
        val = (1 + drv) * in[i] / (1 + drv * DISTO_FABS(in[i]));
        self->base.data[i] = self->y1 = val + (self->y1 - val) * slp;
    }
}

static void transform_ia(asig_disto *self)
{
    int i;
    asig_sample val, slp;
    const asig_sample *in = self->input->data;
    asig_sample drv = self->drive;
    const asig_sample *slope = self->slope_stream->data;

    drv = (drv < 0.0) ? 0.0 : (drv > 0.998) ? 0.998 : drv;
    drv = (2.0 * drv) / (1 - drv);

    for (i = 0; i < self->base.bufsize; i++)
    {
        slp = slope[i];
        slp = (slp < 0.0) ? 0.0 : (slp > 0.999) ? 0.999 : slp;
        val = (1 + drv) * in[i] / (1 + drv * DISTO_FABS(in[i]));
        self->base.data[i] = self->y1 = val + (self->y1 - val) * slp;
    }
}

static void transform_aa(asig_disto *self)
{
    int i;
    asig_sample val, drv, slp;
    const asig_sample *in = self->input->data;
    const asig_sample *drive = self->drive_stream->data;
    const asig_sample *slope = self->slope_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        drv = drive[i];
        drv = (drv < 0.0) ? 0.0 : (drv > 0.998) ? 0.998 : drv;
        slp = slope[i];
        slp = (slp < 0.0) ? 0.0 : (slp > 0.999) ? 0.999 : slp;
        drv = (2.0 * drv) / (1 - drv);
        val = (1 + drv) * in[i] / (1 + drv * DISTO_FABS(in[i]));
        self->base.data[i] = self->y1 = val + (self->y1 - val) * slp;
    }
}

static void select_kernel(asig_disto *self)
{
    /* Index by drive and slope scalar/audio modes. */
    static void (*const kernels[2][2])(asig_disto *) = {
        {transform_ii, transform_ia},
        {transform_ai, transform_aa}
    };
    self->kernel = kernels[self->drive_stream != NULL][self->slope_stream != NULL];
}

static void disto_callback(void *object)
{
    asig_disto_process(object);
}

asig_status asig_disto_init(
    asig_disto *self,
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
    if (!asig_allocator_is_valid(&selected) || !asig_stream_is_valid(input, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, disto_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input = input;
    self->drive = .75;
    self->slope = .5;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_disto_init_from_server(
    asig_disto *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_disto_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_disto_process(asig_disto *self)
{
    self->kernel(self);
    self->base.postprocess(&self->base);
}

void asig_disto_destroy(asig_disto *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_disto_set_input(asig_disto *self, const asig_stream *input)
{
    if (!self || !asig_stream_is_valid(input, self->base.bufsize) || input->data == self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_disto_set_drive(asig_disto *self, double value)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->drive = value;
    self->drive_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_disto_set_drive_stream(asig_disto *self, const asig_stream *source)
{
    if (!self || (source &&
        (!asig_stream_is_valid(source, self->base.bufsize) || source->data == self->base.data)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->drive_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_disto_set_slope(asig_disto *self, double value)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->slope = value;
    self->slope_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_disto_set_slope_stream(asig_disto *self, const asig_stream *source)
{
    if (!self || (source &&
        (!asig_stream_is_valid(source, self->base.bufsize) || source->data == self->base.data)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->slope_stream = source;
    select_kernel(self);

    return ASIG_OK;
}
