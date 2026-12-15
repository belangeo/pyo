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

#include "band_splitter.h"
#include "cache_layout_internal.h"

#include <math.h>
#include <string.h>

#ifdef ASIG_USE_DOUBLE
/* Preserve sample-precision trigonometric and power conversions. */
#define BAND_COS cos
/* Preserve sample-precision sine conversion. */
#define BAND_SIN sin
/* Preserve sample-precision power conversion. */
#define BAND_POW pow
#else
/* Preserve sample-precision trigonometric and power conversions. */
#define BAND_COS cosf
/* Preserve sample-precision sine conversion. */
#define BAND_SIN sinf
/* Preserve sample-precision power conversion. */
#define BAND_POW powf
#endif // ASIG_USE_DOUBLE

static void asig_band_splitter_compute_variables(asig_band_splitter *self, asig_sample q)
{
    int i;
    asig_sample freq;

    for (i = 0; i < self->bands; i++)
    {
        freq = self->band_freqs[i];

        if (freq <= 1)
        {
            freq = 1;
        }
        else if (freq >= self->half_sr)
        {
            freq = self->half_sr;
        }


        asig_sample w0 = self->two_pi_on_sr * freq;
        asig_sample c = BAND_COS(w0);
        asig_sample alpha = BAND_SIN(w0) / (2 * q);

        self->b0[i] = alpha;
        self->b2[i] = -alpha;
        self->a0[i] = 1.0 / (1 + alpha);
        self->a1[i] = -2 * c;
        self->a2[i] = 1 - alpha;
    }
}

static void asig_band_splitter_set_frequencies(asig_band_splitter *self)
{
    int i;
    asig_sample frac = 1. / self->bands;

    for (i = 0; i < self->bands; i++)
    {
        self->band_freqs[i] = BAND_POW(BAND_POW(self->max_freq / self->min_freq, frac), i) * self->min_freq;
    }
}

static void asig_band_splitter_filters_i(asig_band_splitter *self)
{
    asig_sample val;
    int j, i;
    const asig_sample *in = self->input->data;

    if (self->init == 1)
    {
        for (j = 0; j < self->bands; j++)
        {
            self->x1[j] = self->x2[j] = self->y1[j] = self->y2[j] = in[0];
        }

        self->init = 0;
    }

    for (j = 0; j < self->bands; j++)
    {
        for (i = 0; i < self->base.bufsize; i++)
        {
            val = ((self->b0[j] * in[i]) + (self->b2[j] * self->x2[j]) -
                (self->a1[j] * self->y1[j]) - (self->a2[j] * self->y2[j])) * self->a0[j];
            self->y2[j] = self->y1[j];
            self->base.samples[(size_t)i + (size_t)j * (size_t)self->base.bufsize] = self->y1[j] = val;
            self->x2[j] = self->x1[j];
            self->x1[j] = in[i];
        }
    }
}

static void asig_band_splitter_filters_a(asig_band_splitter *self)
{
    asig_sample val;
    int j, i;
    const asig_sample *in = self->input->data;

    if (self->init == 1)
    {
        for (j = 0; j < self->bands; j++)
        {
            self->x1[j] = self->x2[j] = self->y1[j] = self->y2[j] = in[0];
        }

        self->init = 0;
    }

    const asig_sample *q = self->q_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        asig_band_splitter_compute_variables(self, q[i]);

        for (j = 0; j < self->bands; j++)
        {
            val = ((self->b0[j] * in[i]) + (self->b2[j] * self->x2[j]) -
                (self->a1[j] * self->y1[j]) - (self->a2[j] * self->y2[j])) * self->a0[j];
            self->y2[j] = self->y1[j];
            self->base.samples[(size_t)i + (size_t)j * (size_t)self->base.bufsize] = self->y1[j] = val;
            self->x2[j] = self->x1[j];
            self->x1[j] = in[i];
        }
    }
}

static void process_callback(void *object)
{
    asig_band_splitter_process(object);
}

asig_status asig_band_splitter_init(
    asig_band_splitter *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int bands,
    double min_freq,
    double max_freq,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    asig_sample low = min_freq;
    asig_sample high = max_freq;
    asig_sample half_sr = sample_rate / 2.01;
    asig_sample two_pi_on_sr = (2 * 3.14159265358979323846) / sample_rate;
    if (!asig_allocator_is_valid(&selected) || bands <= 0 ||
        !asig_multi_output_size_is_valid(frames, (size_t)bands) ||
        (size_t)bands > SIZE_MAX / sizeof(asig_sample) / 10 || !asig_stream_is_valid(input, frames) ||
        !isfinite(min_freq) || !isfinite(max_freq) || !isfinite(low) || low <= 0 ||
        !isfinite(high) || high <= 0 || !asig_sample_rate_is_valid(sample_rate) ||
        !isfinite(half_sr) || half_sr <= 0 || !isfinite(two_pi_on_sr) || two_pi_on_sr <= 0)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    size_t stride = cache_plane_stride((size_t)bands);
    if (stride > SIZE_MAX / sizeof(asig_sample) / 10)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_multi_output_init(
        &self->base,
        sample_rate,
        frames,
        (size_t)bands,
        &selected,
        process_callback,
        self
    );
    if (status != ASIG_OK)
    {
        asig_band_splitter_destroy(self);

        return status;
    }

    size_t count = stride * 10;
    self->storage = selected.alloc(selected.context, count * sizeof(*self->storage));
    if (!self->storage)
    {
        asig_band_splitter_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->storage, 0, count * sizeof(*self->storage));
    self->bands = bands;
    self->input = input;
    self->min_freq = low;
    self->max_freq = high;
    self->half_sr = half_sr;
    self->two_pi_on_sr = two_pi_on_sr;
    self->init = 1;
    self->q = 1;
    self->band_freqs = self->storage;
    self->x1 = self->band_freqs + stride;
    self->x2 = self->x1 + stride;
    self->y1 = self->x2 + stride;
    self->y2 = self->y1 + stride;
    self->b0 = self->y2 + stride;
    self->b2 = self->b0 + stride;
    self->a0 = self->b2 + stride;
    self->a1 = self->a0 + stride;
    self->a2 = self->a1 + stride;
    asig_band_splitter_set_frequencies(self);
    asig_band_splitter_compute_variables(self, 1);
    self->kernel = asig_band_splitter_filters_i;

    return ASIG_OK;
}

asig_status asig_band_splitter_init_from_server(
    asig_band_splitter *self,
    const asig_server *server,
    const asig_stream *input,
    int bands,
    double min_freq,
    double max_freq,
    const asig_allocator *allocator
)
{
    return asig_band_splitter_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        bands,
        min_freq,
        max_freq,
        allocator
    );
}

void asig_band_splitter_destroy(asig_band_splitter *self)
{
    if (!self)
    {
        return;
    }

    asig_allocator allocator = self->base.allocator;
    if (self->storage)
    {
        allocator.free(allocator.context, self->storage);
    }

    asig_multi_output_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_band_splitter_set_input(asig_band_splitter *self, const asig_stream *input)
{
    if (!self || !self->storage || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (int band = 0; band < self->bands; ++band)
    {
        if (input->data == self->base.outputs[band].data)
        {
            return ASIG_INVALID_ARGUMENT;
        }
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_band_splitter_set_q(asig_band_splitter *self, double value)
{
    if (!self || !self->storage)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->q = value;
    self->q_stream = NULL;
    self->kernel = asig_band_splitter_filters_i;

    return ASIG_OK;
}

asig_status asig_band_splitter_set_q_stream(asig_band_splitter *self, const asig_stream *source)
{
    if (!self || !self->storage || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->q_stream = source;
    self->kernel = source ? asig_band_splitter_filters_a : asig_band_splitter_filters_i;

    return ASIG_OK;
}

void asig_band_splitter_process(asig_band_splitter *self)
{
    self->kernel(self);
}

const asig_stream *asig_band_splitter_get_output(const asig_band_splitter *self, size_t band)
{
    return self ? asig_multi_output_get_output(&self->base, band) : NULL;
}
