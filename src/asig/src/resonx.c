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

#include "resonx.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Build-selected mathematical operations preserve legacy sample precision. */
#ifdef ASIG_USE_DOUBLE
#define FILTER_COS cos
#define FILTER_EXP exp
#define FILTER_SQRT sqrt
#else
#define FILTER_COS cosf
#define FILTER_EXP expf
#define FILTER_SQRT sqrtf
#endif // ASIG_USE_DOUBLE

static void resonx_compute_coeffs(asig_resonx *self, asig_sample freq, asig_sample q)
{
    asig_sample bw;

    if (freq < 0.1)
    {
        freq = 0.1;
    }
    else if (freq > self->nyquist)
    {
        freq = self->nyquist;
    }

    if (q < 0.1)
    {
        q = 0.1;
    }

    bw = freq / q;

    self->b2 = FILTER_EXP(-self->twopi_over_sr * bw);
    self->b1 = (-4.0 * self->b2) / (1.0 + self->b2) * FILTER_COS(freq * self->twopi_over_sr);
    self->a = 1.0 - FILTER_SQRT(self->b2);
}

static void resonx_filters_ii(asig_resonx *self)
{
    asig_sample vin, vout, fr, q;
    int i, j;
    const asig_sample *in = self->input->data;
    fr = self->freq;
    q = self->q;

    if (fr != self->last_freq || q != self->last_q)
    {
        self->last_freq = fr;
        self->last_q = q;
        resonx_compute_coeffs(self, fr, q);
    }

    vout = 0.0;

    for (i = 0; i < self->base.bufsize; i++)
    {
        vin = in[i];

        for (j = 0; j < self->stages; j++)
        {
            vout = self->a * (vin - self->x2[j]) - (self->b1 * self->y1[j]) - (self->b2 * self->y2[j]);
            self->x2[j] = self->x1[j];
            self->x1[j] = vin;
            self->y2[j] = self->y1[j];
            self->y1[j] = vin = vout;
        }

        self->base.data[i] = vout;
    }
}

static void resonx_filters_ai(asig_resonx *self)
{
    asig_sample vin, vout, fr, q;
    int i, j;
    const asig_sample *in = self->input->data;
    const asig_sample *freq = self->freq_stream->data;
    q = self->q;

    vout = 0.0;

    for (i = 0; i < self->base.bufsize; i++)
    {
        vin = in[i];
        fr = freq[i];

        if (fr != self->last_freq || q != self->last_q)
        {
            self->last_freq = fr;
            self->last_q = q;
            resonx_compute_coeffs(self, fr, q);
        }

        for (j = 0; j < self->stages; j++)
        {
            vout = self->a * (vin - self->x2[j]) - (self->b1 * self->y1[j]) - (self->b2 * self->y2[j]);
            self->x2[j] = self->x1[j];
            self->x1[j] = vin;
            self->y2[j] = self->y1[j];
            self->y1[j] = vin = vout;
        }

        self->base.data[i] = vout;
    }
}

static void resonx_filters_ia(asig_resonx *self)
{
    asig_sample vin, vout, fr, q;
    int i, j;
    const asig_sample *in = self->input->data;
    fr = self->freq;
    const asig_sample *qst = self->q_stream->data;

    vout = 0.0;

    for (i = 0; i < self->base.bufsize; i++)
    {
        vin = in[i];
        q = qst[i];

        if (fr != self->last_freq || q != self->last_q)
        {
            self->last_freq = fr;
            self->last_q = q;
            resonx_compute_coeffs(self, fr, q);
        }

        for (j = 0; j < self->stages; j++)
        {
            vout = self->a * (vin - self->x2[j]) - (self->b1 * self->y1[j]) - (self->b2 * self->y2[j]);
            self->x2[j] = self->x1[j];
            self->x1[j] = vin;
            self->y2[j] = self->y1[j];
            self->y1[j] = vin = vout;
        }

        self->base.data[i] = vout;
    }
}

static void resonx_filters_aa(asig_resonx *self)
{
    asig_sample vin, vout, fr, q;
    int i, j;
    const asig_sample *in = self->input->data;
    const asig_sample *freq = self->freq_stream->data;
    const asig_sample *qst = self->q_stream->data;

    vout = 0.0;

    for (i = 0; i < self->base.bufsize; i++)
    {
        vin = in[i];
        fr = freq[i];
        q = qst[i];

        if (fr != self->last_freq || q != self->last_q)
        {
            self->last_freq = fr;
            self->last_q = q;
            resonx_compute_coeffs(self, fr, q);
        }

        for (j = 0; j < self->stages; j++)
        {
            vout = self->a * (vin - self->x2[j]) - (self->b1 * self->y1[j]) - (self->b2 * self->y2[j]);
            self->x2[j] = self->x1[j];
            self->x1[j] = vin;
            self->y2[j] = self->y1[j];
            self->y1[j] = vin = vout;
        }

        self->base.data[i] = vout;
    }
}

static void resonx_select_mode(asig_resonx *self)
{
    int procmode;
    procmode = (self->freq_stream != NULL) + (self->q_stream != NULL) * 10;

    switch (procmode)
    {
        case 0:
            self->process = resonx_filters_ii;
            break;

        case 1:
            self->process = resonx_filters_ai;
            break;

        case 10:
            self->process = resonx_filters_ia;
            break;

        case 11:
            self->process = resonx_filters_aa;
            break;
    }

}

static void process_callback(void *object)
{
    asig_resonx_process(object);
}

asig_status asig_resonx_set_stages(asig_resonx *self, int stages)
{
    if (!self || !self->base.data || stages <= 0 || stages > INT_MAX / 4 ||
        (size_t)stages > (SIZE_MAX / sizeof(asig_sample) - 2) / 4)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    size_t count = (size_t)stages * 4;
    asig_sample *storage = self->base.allocator.alloc(self->base.allocator.context, count * sizeof(*storage));
    if (!storage)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memset(storage, 0, count * sizeof(*storage));
    if (self->storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->storage);
    }

    self->storage = storage;
    self->x1 = storage;
    self->x2 = storage + (size_t)stages * 1;
    self->y1 = storage + (size_t)stages * 2;
    self->y2 = storage + (size_t)stages * 3;
    self->stages = stages;

    return ASIG_OK;
}

asig_status asig_resonx_init(
    asig_resonx *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int stages,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_stream_is_valid(input, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->last_freq = self->last_q = -1.0;
    self->stages = 4;
    self->a = self->b1 = self->b2 = 0.0;
    self->nyquist = (asig_sample)self->base.sr * 0.49;
    self->twopi_over_sr = 6.283185307179586476925286766559 / (asig_sample)self->base.sr;
    self->freq = 1000;
    self->q = 1;
    self->stages = stages;
    self->input = input;
    status = asig_resonx_set_stages(self, stages);
    if (status != ASIG_OK)
    {
        asig_resonx_destroy(self);

        return status;
    }

    resonx_select_mode(self);

    return ASIG_OK;
}

asig_status asig_resonx_init_from_server(
    asig_resonx *self,
    const asig_server *server,
    const asig_stream *input,
    int stages,
    const asig_allocator *allocator
)
{
    return asig_resonx_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        stages,
        allocator
    );
}

void asig_resonx_destroy(asig_resonx *self)
{
    if (!self)
    {
        return;
    }

    if (self->storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->storage);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_resonx_process(asig_resonx *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_resonx_set_input(asig_resonx *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_resonx_set_freq(asig_resonx *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = value;
    self->freq_stream = source;
    resonx_select_mode(self);

    return ASIG_OK;
}

asig_status asig_resonx_set_q(asig_resonx *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->q = value;
    self->q_stream = source;
    resonx_select_mode(self);

    return ASIG_OK;
}

