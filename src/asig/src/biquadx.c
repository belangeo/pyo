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

#include "biquadx.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Build-selected mathematical operations preserve legacy sample precision. */
#ifdef ASIG_USE_DOUBLE
#define FILTER_COS cos
#define FILTER_SIN sin
#else
#define FILTER_COS cosf
#define FILTER_SIN sinf
#endif // ASIG_USE_DOUBLE

static void biquadx_compute_coeffs_lp(asig_biquadx *self)
{
    self->b0 = self->b2 = (1 - self->c) / 2;
    self->b1 = 1 - self->c;
    self->a0 = 1.0 / (1 + self->alpha);
    self->a1 = -2 * self->c;
    self->a2 = 1 - self->alpha;
}

static void biquadx_compute_coeffs_hp(asig_biquadx *self)
{
    self->b0 = (1 + self->c) / 2;
    self->b1 = -(1 + self->c);
    self->b2 = self->b0;
    self->a0 = 1.0 / (1 + self->alpha);
    self->a1 = -2 * self->c;
    self->a2 = 1 - self->alpha;
}

static void biquadx_compute_coeffs_bp(asig_biquadx *self)
{
    self->b0 = self->alpha;
    self->b1 = 0;
    self->b2 = -self->alpha;
    self->a0 = 1.0 / (1 + self->alpha);
    self->a1 = -2 * self->c;
    self->a2 = 1 - self->alpha;
}

static void biquadx_compute_coeffs_bs(asig_biquadx *self)
{
    self->b0 = 1;
    self->b1 = self->a1 = -2 * self->c;
    self->b2 = 1;
    self->a0 = 1.0 / (1 + self->alpha);
    self->a2 = 1 - self->alpha;
}

static void biquadx_compute_coeffs_ap(asig_biquadx *self)
{
    self->b0 = self->a2 = 1 - self->alpha;
    self->b1 = self->a1 = -2 * self->c;
    self->b2 = 1 + self->alpha;
    self->a0 = 1.0 / (1 + self->alpha);
}

static void biquadx_compute_variables(asig_biquadx *self, asig_sample freq, asig_sample q)
{
    if (freq <= 1)
    {
        freq = 1;
    }
    else if (freq >= self->nyquist)
    {
        freq = self->nyquist;
    }

    if (q < 0.1)
    {
        q = 0.1;
    }

    self->w0 = 6.283185307179586476925286766559 * freq / self->base.sr;
    self->c = FILTER_COS(self->w0);
    self->alpha = FILTER_SIN(self->w0) / (2 * q);
    (*self->coeffs_func_ptr)(self);
}

static void biquadx_filters_ii(asig_biquadx *self)
{
    asig_sample vin, vout;
    int i, j;
    const asig_sample *in = self->input->data;

    if (self->init == 1)
    {
        for (i = 0; i < self->stages; i++)
        {
            self->x1[i] = self->x2[i] = self->y1[i] = self->y2[i] = in[0];
        }

        self->init = 0;
    }

    vout = 0.0;

    for (i = 0; i < self->base.bufsize; i++)
    {
        vin = in[i];

        for (j = 0; j < self->stages; j++)
        {
            vout = ( (self->b0 * vin) + (self->b1 * self->x1[j]) + (self->b2 * self->x2[j]) - (self->a1 * self->y1[j]) - (self->a2 * self->y2[j]) ) * self->a0;
            self->x2[j] = self->x1[j];
            self->x1[j] = vin;
            self->y2[j] = self->y1[j];
            self->y1[j] = vin = vout;
        }

        self->base.data[i] = vout;
    }
}

static void biquadx_filters_ai(asig_biquadx *self)
{
    asig_sample vin, vout, q;
    int i, j;
    const asig_sample *in = self->input->data;

    if (self->init == 1)
    {
        for (i = 0; i < self->stages; i++)
        {
            self->x1[i] = self->x2[i] = self->y1[i] = self->y2[i] = in[0];
        }

        self->init = 0;
    }

    const asig_sample *fr = self->freq_stream->data;
    q = self->q;

    vout = 0.0;

    for (i = 0; i < self->base.bufsize; i++)
    {
        biquadx_compute_variables(self, fr[i], q);
        vin = in[i];

        for (j = 0; j < self->stages; j++)
        {
            vout = ( (self->b0 * vin) + (self->b1 * self->x1[j]) + (self->b2 * self->x2[j]) - (self->a1 * self->y1[j]) - (self->a2 * self->y2[j]) ) * self->a0;
            self->x2[j] = self->x1[j];
            self->x1[j] = vin;
            self->y2[j] = self->y1[j];
            self->y1[j] = vin = vout;
        }

        self->base.data[i] = vout;
    }
}

static void biquadx_filters_ia(asig_biquadx *self)
{
    asig_sample vin, vout, fr;
    int i, j;
    const asig_sample *in = self->input->data;

    if (self->init == 1)
    {
        for (i = 0; i < self->stages; i++)
        {
            self->x1[i] = self->x2[i] = self->y1[i] = self->y2[i] = in[0];
        }

        self->init = 0;
    }

    fr = self->freq;
    const asig_sample *q = self->q_stream->data;

    vout = 0.0;

    for (i = 0; i < self->base.bufsize; i++)
    {
        biquadx_compute_variables(self, fr, q[i]);
        vin = in[i];

        for (j = 0; j < self->stages; j++)
        {
            vout = ( (self->b0 * vin) + (self->b1 * self->x1[j]) + (self->b2 * self->x2[j]) - (self->a1 * self->y1[j]) - (self->a2 * self->y2[j]) ) * self->a0;
            self->x2[j] = self->x1[j];
            self->x1[j] = vin;
            self->y2[j] = self->y1[j];
            self->y1[j] = vin = vout;
        }

        self->base.data[i] = vout;
    }
}

static void biquadx_filters_aa(asig_biquadx *self)
{
    asig_sample vin, vout;
    int i, j;
    const asig_sample *in = self->input->data;

    if (self->init == 1)
    {
        for (i = 0; i < self->stages; i++)
        {
            self->x1[i] = self->x2[i] = self->y1[i] = self->y2[i] = in[0];
        }

        self->init = 0;
    }

    const asig_sample *fr = self->freq_stream->data;
    const asig_sample *q = self->q_stream->data;

    vout = 0.0;

    for (i = 0; i < self->base.bufsize; i++)
    {
        biquadx_compute_variables(self, fr[i], q[i]);
        vin = in[i];

        for (j = 0; j < self->stages; j++)
        {
            vout = ( (self->b0 * vin) + (self->b1 * self->x1[j]) + (self->b2 * self->x2[j]) - (self->a1 * self->y1[j]) - (self->a2 * self->y2[j]) ) * self->a0;
            self->x2[j] = self->x1[j];
            self->x1[j] = vin;
            self->y2[j] = self->y1[j];
            self->y1[j] = vin = vout;
        }

        self->base.data[i] = vout;
    }
}

static void biquadx_select_mode(asig_biquadx *self)
{
    int procmode;
    procmode = (self->freq_stream != NULL) + (self->q_stream != NULL) * 10;

    switch (self->filtertype)
    {
        case 0:
            self->coeffs_func_ptr = biquadx_compute_coeffs_lp;
            break;

        case 1:
            self->coeffs_func_ptr = biquadx_compute_coeffs_hp;
            break;

        case 2:
            self->coeffs_func_ptr = biquadx_compute_coeffs_bp;
            break;

        case 3:
            self->coeffs_func_ptr = biquadx_compute_coeffs_bs;
            break;

        case 4:
            self->coeffs_func_ptr = biquadx_compute_coeffs_ap;
            break;
    }

    switch (procmode)
    {
        case 0:
            biquadx_compute_variables(self, self->freq, self->q);
            self->process = biquadx_filters_ii;
            break;

        case 1:
            self->process = biquadx_filters_ai;
            break;

        case 10:
            self->process = biquadx_filters_ia;
            break;

        case 11:
            self->process = biquadx_filters_aa;
            break;
    }

}

static void process_callback(void *object)
{
    asig_biquadx_process(object);
}

asig_status asig_biquadx_set_stages(asig_biquadx *self, int stages)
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
    self->init = 1;

    return ASIG_OK;
}

asig_status asig_biquadx_init(
    asig_biquadx *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int filtertype,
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
    if (!asig_stream_is_valid(input, frames) ||
        filtertype < 0 ||
        filtertype > 4)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->filtertype = 0;
    self->stages = 4;
    self->init = 1;
    self->nyquist = (asig_sample)self->base.sr * 0.49;
    self->freq = 1000;
    self->q = 1;
    self->filtertype = filtertype;
    self->stages = stages;
    self->input = input;
    status = asig_biquadx_set_stages(self, stages);
    if (status != ASIG_OK)
    {
        asig_biquadx_destroy(self);

        return status;
    }

    biquadx_select_mode(self);

    return ASIG_OK;
}

asig_status asig_biquadx_init_from_server(
    asig_biquadx *self,
    const asig_server *server,
    const asig_stream *input,
    int filtertype,
    int stages,
    const asig_allocator *allocator
)
{
    return asig_biquadx_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        filtertype,
        stages,
        allocator
    );
}

void asig_biquadx_destroy(asig_biquadx *self)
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

void asig_biquadx_process(asig_biquadx *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_biquadx_set_input(asig_biquadx *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_biquadx_set_freq(asig_biquadx *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = value;
    self->freq_stream = source;
    biquadx_select_mode(self);

    return ASIG_OK;
}

asig_status asig_biquadx_set_q(asig_biquadx *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->q = value;
    self->q_stream = source;
    biquadx_select_mode(self);

    return ASIG_OK;
}

asig_status asig_biquadx_set_type(asig_biquadx *self, int filtertype)
{
    if (!self || !self->base.data || filtertype < 0 || filtertype > 4)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->filtertype = filtertype;
    biquadx_select_mode(self);

    return ASIG_OK;
}
