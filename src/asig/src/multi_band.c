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

#include "multi_band.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

/* Match the legacy double-precision constants and crossover coefficient evaluation. */
#define MULTI_BAND_PI 3.14159265358979323846
/* Full turn in radians. */
#define MULTI_BAND_TWO_PI (2 * MULTI_BAND_PI)

static int compute_coefficients(double sample_rate, double freq, double *coefficients)
{
    double wc = MULTI_BAND_TWO_PI * freq;
    double wc2 = wc * wc;
    double wc3 = wc2 * wc;
    double wc4 = wc2 * wc2;
    double k = wc / tan(MULTI_BAND_PI * freq / sample_rate);
    double k2 = k * k;
    double k3 = k2 * k;
    double k4 = k2 * k2;
    double sqrt2 = sqrt(2.0);
    double sq_tmp1 = sqrt2 * wc3 * k;
    double sq_tmp2 = sqrt2 * wc * k3;
    double a_tmp = 4.0 * wc2 * k2 + 2.0 * sq_tmp1 + k4 + 2.0 * sq_tmp2 + wc4;
    double wc4_a_tmp = wc4 / a_tmp;
    double k4_a_tmp = k4 / a_tmp;

    /* common */
    coefficients[0] = (4.0 * (wc4 + sq_tmp1 - k4 - sq_tmp2)) / a_tmp;
    coefficients[1] = (6.0 * wc4 - 8.0 * wc2 * k2 + 6.0 * k4) / a_tmp;
    coefficients[2] = (4.0 * (wc4 - sq_tmp1 + sq_tmp2 - k4)) / a_tmp;
    coefficients[3] = (k4 - 2.0 * sq_tmp1 + wc4 - 2.0 * sq_tmp2 + 4.0 * wc2 * k2) / a_tmp;

    /* lowpass */
    coefficients[4] = wc4_a_tmp;
    coefficients[5] = 4.0 * wc4_a_tmp;
    coefficients[6] = 6.0 * wc4_a_tmp;

    /* highpass */
    coefficients[7] = k4_a_tmp;
    coefficients[8] = -4.0 * k4_a_tmp;
    coefficients[9] = 6.0 * k4_a_tmp;
    for (int i = 0; i < 10; i++)
    {
        if (!isfinite(coefficients[i]))
        {
            return 0;
        }
    }

    return 1;
}

static void multi_band_callback(void *object)
{
    asig_multi_band_process(object);
}

asig_status asig_multi_band_init(
    asig_multi_band *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int bands,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_stream_is_valid(input, frames) || frames <= 0 ||
        (size_t)frames > SIZE_MAX / sizeof(asig_sample) / 4)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (bands < 2)
    {
        bands = 2;
    }
    else if (bands > 16)
    {
        bands = 16;
    }

    asig_status status = asig_multi_output_init(
        &self->base,
        sample_rate,
        frames,
        (size_t)bands,
        &selected,
        multi_band_callback,
        self
    );
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input = input;
    self->nbands = bands;
    self->scratch = selected.alloc(selected.context, 4 * (size_t)frames * sizeof(*self->scratch));
    if (!self->scratch)
    {
        asig_multi_band_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    double frequencies[15];
    double step = 1.0 / self->nbands;
    for (int i = 0; i < self->nbands - 1; i++)
    {
        double norm = pow((i + 1) * step, 3);
        frequencies[i] = norm * 14950 + 50;
    }

    status = asig_multi_band_set_frequencies(self, frequencies, (size_t)self->nbands - 1);
    if (status != ASIG_OK)
    {
        asig_multi_band_destroy(self);
    }

    return status;
}

asig_status asig_multi_band_init_from_server(
    asig_multi_band *self,
    const asig_server *server,
    const asig_stream *input,
    int bands,
    const asig_allocator *allocator
)
{
    return asig_multi_band_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        bands,
        allocator
    );
}

void asig_multi_band_destroy(asig_multi_band *self)
{
    if (!self)
    {
        return;
    }

    if (self->scratch)
    {
        self->base.allocator.free(self->base.allocator.context, self->scratch);
    }

    asig_multi_output_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_multi_band_set_input(asig_multi_band *self, const asig_stream *input)
{
    if (!self || !asig_stream_is_valid(input, self->base.bufsize) || !self->base.samples)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    uintptr_t address = (uintptr_t)input->data;
    uintptr_t outputs = (uintptr_t)self->base.samples;
    uintptr_t scratch = (uintptr_t)self->scratch;
    size_t bytes = (size_t)self->base.bufsize * sizeof(asig_sample);
    if ((address >= outputs && address - outputs < self->base.output_count * bytes) ||
        (address >= scratch && address - scratch < 4 * bytes))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_multi_band_set_frequencies(asig_multi_band *self, const double *frequencies, size_t count)
{
    if (!self || !self->base.samples || !frequencies || count != (size_t)self->nbands - 1)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    double prepared[15][10];
    double requested[15];
    for (size_t i = 0; i < count; i++)
    {
        requested[i] = frequencies[i];
        if (!isfinite(requested[i]) || !compute_coefficients(self->base.sr, requested[i], prepared[i]))
        {
            return ASIG_INVALID_ARGUMENT;
        }
    }

    for (size_t i = 0; i < count; i++)
    {
        self->b1[i] = prepared[i][0];
        self->b2[i] = prepared[i][1];
        self->b3[i] = prepared[i][2];
        self->b4[i] = prepared[i][3];
        self->la0[i] = prepared[i][4];
        self->la1[i] = prepared[i][5];
        self->la2[i] = prepared[i][6];
        self->ha0[i] = prepared[i][7];
        self->ha1[i] = prepared[i][8];
        self->ha2[i] = prepared[i][9];
        self->frequencies[i] = requested[i];
    }

    return ASIG_OK;
}

static int multi_band_splitter(
    asig_multi_band *self,
    asig_sample *input,
    asig_sample *outlow,
    asig_sample *outhigh,
    int bound,
    int filtercount
)
{
    int i, indl = filtercount, indh = filtercount + 1;
    double val, inval;

    for (i = 0; i < self->base.bufsize; i++)
    {
        inval = (double)input[i];
        /* lowpass */
        val = self->la0[bound] * inval + self->la1[bound] * self->x1[indl] + self->la2[bound] * self->x2[indl] +
              self->la1[bound] * self->x3[indl] + self->la0[bound] * self->x4[indl] - self->b1[bound] * self->y1[indl] -
              self->b2[bound] * self->y2[indl] - self->b3[bound] * self->y3[indl] - self->b4[bound] * self->y4[indl];
        self->y4[indl] = self->y3[indl];
        self->y3[indl] = self->y2[indl];
        self->y2[indl] = self->y1[indl];
        self->y1[indl] = val;
        self->x4[indl] = self->x3[indl];
        self->x3[indl] = self->x2[indl];
        self->x2[indl] = self->x1[indl];
        self->x1[indl] = inval;
        outlow[i] = (asig_sample)val;

        /* highpass */
        val = self->ha0[bound] * inval + self->ha1[bound] * self->x1[indh] + self->ha2[bound] * self->x2[indh] +
              self->ha1[bound] * self->x3[indh] + self->ha0[bound] * self->x4[indh] - self->b1[bound] * self->y1[indh] -
              self->b2[bound] * self->y2[indh] - self->b3[bound] * self->y3[indh] - self->b4[bound] * self->y4[indh];
        self->y4[indh] = self->y3[indh];
        self->y3[indh] = self->y2[indh];
        self->y2[indh] = self->y1[indh];
        self->y1[indh] = val;
        self->x4[indh] = self->x3[indh];
        self->x3[indh] = self->x2[indh];
        self->x2[indh] = self->x1[indh];
        self->x1[indh] = inval;
        outhigh[i] = (asig_sample)val;
    }

    return filtercount + 2;
}

static int multi_band_phase_align(asig_multi_band *self, asig_sample *input, int bound, int filtercount)
{
    int i, indl = filtercount, indh = filtercount + 1;
    double val, inval;
    asig_sample *tmplow = self->scratch + 2 * (size_t)self->base.bufsize;
    asig_sample *tmphigh = self->scratch + 3 * (size_t)self->base.bufsize;

    for (i = 0; i < self->base.bufsize; i++)
    {
        inval = (double)input[i];
        /* lowpass */
        val = self->la0[bound] * inval + self->la1[bound] * self->x1[indl] + self->la2[bound] * self->x2[indl] +
              self->la1[bound] * self->x3[indl] + self->la0[bound] * self->x4[indl] - self->b1[bound] * self->y1[indl] -
              self->b2[bound] * self->y2[indl] - self->b3[bound] * self->y3[indl] - self->b4[bound] * self->y4[indl];
        self->y4[indl] = self->y3[indl];
        self->y3[indl] = self->y2[indl];
        self->y2[indl] = self->y1[indl];
        self->y1[indl] = val;
        self->x4[indl] = self->x3[indl];
        self->x3[indl] = self->x2[indl];
        self->x2[indl] = self->x1[indl];
        self->x1[indl] = inval;
        tmplow[i] = (asig_sample)val;

        /* highpass */
        val = self->ha0[bound] * inval + self->ha1[bound] * self->x1[indh] + self->ha2[bound] * self->x2[indh] +
              self->ha1[bound] * self->x3[indh] + self->ha0[bound] * self->x4[indh] - self->b1[bound] * self->y1[indh] -
              self->b2[bound] * self->y2[indh] - self->b3[bound] * self->y3[indh] - self->b4[bound] * self->y4[indh];
        self->y4[indh] = self->y3[indh];
        self->y3[indh] = self->y2[indh];
        self->y2[indh] = self->y1[indh];
        self->y1[indh] = val;
        self->x4[indh] = self->x3[indh];
        self->x3[indh] = self->x2[indh];
        self->x2[indh] = self->x1[indh];
        self->x1[indh] = inval;
        tmphigh[i] = (asig_sample)val;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        input[i] = tmplow[i] + tmphigh[i];
    }

    return filtercount + 2;
}

void asig_multi_band_process(asig_multi_band *self)
{
    int i, bound, align, filtercount = 0;
    int bounds = self->nbands - 1;
    asig_sample *input;
    asig_sample *outlow = self->scratch;
    asig_sample *outhigh = self->scratch + self->base.bufsize;

    asig_sample *in = self->input->data;

    input = in;

    for (bound = 0; bound < bounds; bound++)
    {
        filtercount = multi_band_splitter(self, input, outlow, outhigh, bound, filtercount);

        for (align = bound + 1; align < bounds; align++)
        {
            filtercount = multi_band_phase_align(self, outlow, align, filtercount);
        }

        for (i = 0; i < self->base.bufsize; i++)
        {
            self->base.samples[i + bound * self->base.bufsize] = outlow[i];
        }

        input = outhigh;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.samples[i + bounds * self->base.bufsize] = outhigh[i];
    }
}

const asig_stream *asig_multi_band_get_output(const asig_multi_band *self, size_t band)
{
    return self ? asig_multi_output_get_output(&self->base, band) : NULL;
}
