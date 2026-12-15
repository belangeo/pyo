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

#include "mirror.h"

#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

/* Preserve each rounded reflection while detecting a stalled two-cycle. */
static asig_sample mirror_reflect(asig_sample value, asig_sample minimum, asig_sample maximum)
{
    asig_sample previous = NAN;
    while (value > maximum || value < minimum)
    {
        asig_sample before = value;
        if (value > maximum)
        {
            value = maximum + maximum - value;
        }
        else
        {
            value = minimum + minimum - value;
        }

        if (value == previous && (value > maximum || value < minimum))
        {
            return NAN;
        }

        previous = before;
    }

    return value;
}

static void asig_mirror_transform_ii(asig_mirror *self)
{
    asig_sample val, avg;
    int i;
    const asig_sample *in = self->input->data;
    asig_sample mi = self->min;
    asig_sample ma = self->max;

    if (mi >= ma)
    {
        avg = (mi + ma) * 0.5;

        for (i = 0; i < self->base.bufsize; i++)
        {
            self->base.data[i] = avg;
        }
    }
    else
    {
        for (i = 0; i < self->base.bufsize; i++)
        {
            val = in[i];

            val = mirror_reflect(val, mi, ma);

            self->base.data[i] = val;
        }
    }
}

static void asig_mirror_transform_ai(asig_mirror *self)
{
    asig_sample val, avg, mi;
    int i;
    const asig_sample *in = self->input->data;
    const asig_sample *mini = self->min_stream->data;
    asig_sample ma = self->max;

    for (i = 0; i < self->base.bufsize; i++)
    {
        val = in[i];
        mi = mini[i];

        if (mi >= ma)
        {
            avg = (mi + ma) * 0.5;
            self->base.data[i] = avg;
        }
        else
        {
            val = mirror_reflect(val, mi, ma);

            self->base.data[i] = val;
        }
    }
}

static void asig_mirror_transform_ia(asig_mirror *self)
{
    asig_sample val, avg, ma;
    int i;
    const asig_sample *in = self->input->data;
    asig_sample mi = self->min;
    const asig_sample *maxi = self->max_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        val = in[i];
        ma = maxi[i];

        if (mi >= ma)
        {
            avg = (mi + ma) * 0.5;
            self->base.data[i] = avg;
        }
        else
        {
            val = mirror_reflect(val, mi, ma);

            self->base.data[i] = val;
        }
    }
}

static void asig_mirror_transform_aa(asig_mirror *self)
{
    asig_sample val, avg, mi, ma;
    int i;
    const asig_sample *in = self->input->data;
    const asig_sample *mini = self->min_stream->data;
    const asig_sample *maxi = self->max_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        val = in[i];
        mi = mini[i];
        ma = maxi[i];

        if (mi >= ma)
        {
            avg = (mi + ma) * 0.5;
            self->base.data[i] = avg;
        }
        else
        {
            val = mirror_reflect(val, mi, ma);

            self->base.data[i] = val;
        }
    }
}

static void select_kernel(asig_mirror *self)
{
    /* Boundary mode bits select the original scalar/audio kernel pair. */
    static void (*const kernels[4])(asig_mirror *self) = {
        asig_mirror_transform_ii,
        asig_mirror_transform_ai,
        asig_mirror_transform_ia,
        asig_mirror_transform_aa
    };
    self->kernel = kernels[(self->min_stream != NULL) + 2 * (self->max_stream != NULL)];
}

static void mirror_callback(void *object)
{
    asig_mirror_process(object);
}

static int source_is_valid(const asig_mirror *self, const asig_stream *source)
{
    if (!self || !self->base.data || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return 0;
    }

    uintptr_t address = (uintptr_t)source->data;
    uintptr_t output = (uintptr_t)self->base.data;

    return address < output || address - output >= (size_t)self->base.bufsize * sizeof(asig_sample);
}

asig_status asig_mirror_init(
    asig_mirror *self,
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
    if (!asig_stream_is_valid(input, frames) || frames <= 0)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, mirror_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input = input;
    self->max = 1;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_mirror_init_from_server(
    asig_mirror *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_mirror_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_mirror_destroy(asig_mirror *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_mirror_set_input(asig_mirror *self, const asig_stream *input)
{
    if (!source_is_valid(self, input))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_mirror_set_min(asig_mirror *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->min = value;
    self->min_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_mirror_set_min_stream(asig_mirror *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->min_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_mirror_set_max(asig_mirror *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->max = value;
    self->max_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_mirror_set_max_stream(asig_mirror *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->max_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

void asig_mirror_process(asig_mirror *self)
{
    self->kernel(self);
    self->base.postprocess(&self->base);
}
