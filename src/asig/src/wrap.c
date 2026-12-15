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

#include "wrap.h"

#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

static void asig_wrap_transform_ii(asig_wrap *self)
{
    asig_sample val, avg, rng, tmp;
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
        rng = ma - mi;

        for (i = 0; i < self->base.bufsize; i++)
        {
            val = in[i];
            tmp = (val - mi) / rng;

            if (tmp >= 1.0)
            {
                if (!isfinite(tmp) || (double)tmp >= (double)INT_MAX + 1)
                {
                    self->base.data[i] = NAN;
                    continue;
                }

                tmp -= (int)tmp;
                val = tmp * rng + mi;
            }
            else if (tmp < 0)
            {
                if (!isfinite(tmp) || (double)(-tmp) >= (double)INT_MAX)
                {
                    self->base.data[i] = NAN;
                    continue;
                }

                tmp += (int)(-tmp) + 1;
                val = tmp * rng + mi;

                if (val == ma)
                {
                    val = mi;
                }

            }

            self->base.data[i] = val;
        }
    }
}

static void asig_wrap_transform_ai(asig_wrap *self)
{
    asig_sample val, avg, rng, tmp, mi;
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
            rng = ma - mi;
            tmp = (val - mi) / rng;

            if (tmp >= 1.0)
            {
                if (!isfinite(tmp) || (double)tmp >= (double)INT_MAX + 1)
                {
                    self->base.data[i] = NAN;
                    continue;
                }

                tmp -= (int)tmp;
                val = tmp * rng + mi;
            }
            else if (tmp < 0)
            {
                if (!isfinite(tmp) || (double)(-tmp) >= (double)INT_MAX)
                {
                    self->base.data[i] = NAN;
                    continue;
                }

                tmp += (int)(-tmp) + 1;
                val = tmp * rng + mi;

                if (val == ma)
                {
                    val = mi;
                }

            }

            self->base.data[i] = val;
        }
    }
}

static void asig_wrap_transform_ia(asig_wrap *self)
{
    asig_sample val, avg, rng, tmp, ma;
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
            rng = ma - mi;
            tmp = (val - mi) / rng;

            if (tmp >= 1.0)
            {
                if (!isfinite(tmp) || (double)tmp >= (double)INT_MAX + 1)
                {
                    self->base.data[i] = NAN;
                    continue;
                }

                tmp -= (int)tmp;
                val = tmp * rng + mi;
            }
            else if (tmp < 0)
            {
                if (!isfinite(tmp) || (double)(-tmp) >= (double)INT_MAX)
                {
                    self->base.data[i] = NAN;
                    continue;
                }

                tmp += (int)(-tmp) + 1;
                val = tmp * rng + mi;

                if (val == ma)
                {
                    val = mi;
                }

            }

            self->base.data[i] = val;
        }
    }
}

static void asig_wrap_transform_aa(asig_wrap *self)
{
    asig_sample val, avg, rng, tmp, mi, ma;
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
            rng = ma - mi;
            tmp = (val - mi) / rng;

            if (tmp >= 1.0)
            {
                if (!isfinite(tmp) || (double)tmp >= (double)INT_MAX + 1)
                {
                    self->base.data[i] = NAN;
                    continue;
                }

                tmp -= (int)tmp;
                val = tmp * rng + mi;
            }
            else if (tmp < 0)
            {
                if (!isfinite(tmp) || (double)(-tmp) >= (double)INT_MAX)
                {
                    self->base.data[i] = NAN;
                    continue;
                }

                tmp += (int)(-tmp) + 1;
                val = tmp * rng + mi;

                if (val == ma)
                {
                    val = mi;
                }

            }

            self->base.data[i] = val;
        }
    }
}

static void select_kernel(asig_wrap *self)
{
    /* Boundary mode bits select the original scalar/audio kernel pair. */
    static void (*const kernels[4])(asig_wrap *self) = {
        asig_wrap_transform_ii,
        asig_wrap_transform_ai,
        asig_wrap_transform_ia,
        asig_wrap_transform_aa
    };
    self->kernel = kernels[(self->min_stream != NULL) + 2 * (self->max_stream != NULL)];
}

static void wrap_callback(void *object)
{
    asig_wrap_process(object);
}

static int source_is_valid(const asig_wrap *self, const asig_stream *source)
{
    if (!self || !self->base.data || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return 0;
    }

    uintptr_t address = (uintptr_t)source->data;
    uintptr_t output = (uintptr_t)self->base.data;

    return address < output || address - output >= (size_t)self->base.bufsize * sizeof(asig_sample);
}

asig_status asig_wrap_init(
    asig_wrap *self,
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

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, wrap_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input = input;
    self->max = 1;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_wrap_init_from_server(
    asig_wrap *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_wrap_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_wrap_destroy(asig_wrap *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_wrap_set_input(asig_wrap *self, const asig_stream *input)
{
    if (!source_is_valid(self, input))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_wrap_set_min(asig_wrap *self, double value)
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

asig_status asig_wrap_set_min_stream(asig_wrap *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->min_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_wrap_set_max(asig_wrap *self, double value)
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

asig_status asig_wrap_set_max_stream(asig_wrap *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->max_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

void asig_wrap_process(asig_wrap *self)
{
    self->kernel(self);
    self->base.postprocess(&self->base);
}
