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

#include "four_band.h"

#include <math.h>
#include <string.h>

static void four_band_compute_variables(asig_four_band *self, double freq, int bound)
{
    double wc = 6.283185307179586476925286766559 * freq;
    double wc2 = wc * wc;
    double wc3 = wc2 * wc;
    double wc4 = wc2 * wc2;
    double k = wc / tan(3.1415926535897932384626433832795 * freq / self->base.sr);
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
    self->b1[bound] = (4.0 * (wc4 + sq_tmp1 - k4 - sq_tmp2)) / a_tmp;
    self->b2[bound] = (6.0 * wc4 - 8.0 * wc2 * k2 + 6.0 * k4) / a_tmp;
    self->b3[bound] = (4.0 * (wc4 - sq_tmp1 + sq_tmp2 - k4)) / a_tmp;
    self->b4[bound] = (k4 - 2.0 * sq_tmp1 + wc4 - 2.0 * sq_tmp2 + 4.0 * wc2 * k2) / a_tmp;

    /* lowpass */
    self->la0[bound] = wc4_a_tmp;
    self->la1[bound] = 4.0 * wc4_a_tmp;
    self->la2[bound] = 6.0 * wc4_a_tmp;

    /* highpass */
    self->ha0[bound] = k4_a_tmp;
    self->ha1[bound] = -4.0 * k4_a_tmp;
    self->ha2[bound] = 6.0 * k4_a_tmp;
}

static int four_band_splitter(
    asig_four_band *self,
    const asig_sample *input,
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

static int four_band_phase_align(asig_four_band *self, asig_sample *input, int bound, int filtercount)
{
    int i, indl = filtercount, indh = filtercount + 1;
    double val, inval;
    asig_sample *tmplow = self->scratch + (size_t)2 * self->base.bufsize;
    asig_sample *tmphigh = self->scratch + (size_t)3 * self->base.bufsize;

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

static void process_filters(asig_four_band *self, double f1, double f2, double f3)
{
    int i, bound, align, filtercount = 0;
    int bounds = 3;
    const asig_sample *input;
    asig_sample *outlow = self->scratch;
    asig_sample *outhigh = self->scratch + self->base.bufsize;

    if (f1 != self->last_freq1)
    {
        self->last_freq1 = f1;
        four_band_compute_variables(self, f1, 0);
    }

    if (f2 != self->last_freq2)
    {
        self->last_freq2 = f2;
        four_band_compute_variables(self, f2, 1);
    }

    if (f3 != self->last_freq3)
    {
        self->last_freq3 = f3;
        four_band_compute_variables(self, f3, 2);
    }

    input = self->input->data;

    for (bound = 0; bound < bounds; bound++)
    {
        filtercount = four_band_splitter(self, input, outlow, outhigh, bound, filtercount);

        for (align = bound + 1; align < bounds; align++)
        {
            filtercount = four_band_phase_align(self, outlow, align, filtercount);
        }

        for (i = 0; i < self->base.bufsize; i++)
        {
            self->base.samples[(size_t)i + (size_t)bound * self->base.bufsize] = outlow[i];
        }

        input = outhigh;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.samples[(size_t)i + (size_t)bounds * self->base.bufsize] = outhigh[i];
    }
}

static void process_mode_0(asig_four_band *self)
{
    process_filters(self, self->freq1, self->freq2, self->freq3);
}

static void process_mode_1(asig_four_band *self)
{
    process_filters(self, self->freq1_stream->data[0], self->freq2, self->freq3);
}

static void process_mode_2(asig_four_band *self)
{
    process_filters(self, self->freq1, self->freq2_stream->data[0], self->freq3);
}

static void process_mode_3(asig_four_band *self)
{
    process_filters(self, self->freq1_stream->data[0], self->freq2_stream->data[0], self->freq3);
}

static void process_mode_4(asig_four_band *self)
{
    process_filters(self, self->freq1, self->freq2, self->freq3_stream->data[0]);
}

static void process_mode_5(asig_four_band *self)
{
    process_filters(self, self->freq1_stream->data[0], self->freq2, self->freq3_stream->data[0]);
}

static void process_mode_6(asig_four_band *self)
{
    process_filters(self, self->freq1, self->freq2_stream->data[0], self->freq3_stream->data[0]);
}

static void process_mode_7(asig_four_band *self)
{
    process_filters(self, self->freq1_stream->data[0], self->freq2_stream->data[0], self->freq3_stream->data[0]);
}

static void select_kernel(asig_four_band *self)
{
    /* Each bit selects one frequency stream instead of its retained scalar. */
    static void (*const kernels[8])(asig_four_band *) = {
        process_mode_0, process_mode_1, process_mode_2, process_mode_3,
        process_mode_4, process_mode_5, process_mode_6, process_mode_7
    };
    int mode = (self->freq1_stream != NULL) + 2 * (self->freq2_stream != NULL) +
        4 * (self->freq3_stream != NULL);
    self->kernel = kernels[mode];
}

static void four_band_callback(void *object)
{
    asig_four_band_process(object);
}

/* Validate borrowed connections and reject direct feedback from any raw component. */
static int source_is_valid(const asig_four_band *self, const asig_stream *source)
{
    if (!asig_stream_is_valid(source, self->base.bufsize))
    {
        return 0;
    }

    for (size_t band = 0; band < self->base.output_count; band++)
    {
        if (source->data == self->base.outputs[band].data)
        {
            return 0;
        }
    }

    return 1;
}

asig_status asig_four_band_init(
    asig_four_band *self,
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

    asig_status status = asig_multi_output_init(
        &self->base,
        sample_rate,
        frames,
        4,
        &selected,
        four_band_callback,
        self
    );
    if (status != ASIG_OK)
    {
        return status;
    }

    self->scratch = selected.alloc(selected.context, (size_t)frames * 4 * sizeof(asig_sample));
    if (!self->scratch)
    {
        asig_four_band_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    self->input = input;
    self->freq1 = 150;
    self->freq2 = 500;
    self->freq3 = 2000;
    self->last_freq1 = self->last_freq2 = self->last_freq3 = -1;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_four_band_init_from_server(
    asig_four_band *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_four_band_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_four_band_process(asig_four_band *self)
{
    self->kernel(self);
}

const asig_stream *asig_four_band_get_output(const asig_four_band *self, size_t band)
{
    return self ? asig_multi_output_get_output(&self->base, band) : NULL;
}

asig_status asig_four_band_set_input(asig_four_band *self, const asig_stream *input)
{
    if (!self || !source_is_valid(self, input))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

void asig_four_band_destroy(asig_four_band *self)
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

asig_status asig_four_band_set_freq1(asig_four_band *self, double value)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq1 = value;
    self->freq1_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_four_band_set_freq1_stream(asig_four_band *self, const asig_stream *source)
{
    if (!self || (source && !source_is_valid(self, source)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq1_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_four_band_set_freq2(asig_four_band *self, double value)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq2 = value;
    self->freq2_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_four_band_set_freq2_stream(asig_four_band *self, const asig_stream *source)
{
    if (!self || (source && !source_is_valid(self, source)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq2_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_four_band_set_freq3(asig_four_band *self, double value)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq3 = value;
    self->freq3_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_four_band_set_freq3_stream(asig_four_band *self, const asig_stream *source)
{
    if (!self || (source && !source_is_valid(self, source)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq3_stream = source;
    select_kernel(self);

    return ASIG_OK;
}
