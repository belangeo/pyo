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

#include "cross_fm.h"
#include "oscillator_internal.h"

static void cross_fm_readframes(asig_cross_fm *self)
{
    asig_sample mod_freq, mod_amp, mod_delta, mod_val, car_freq, car_amp, car_delta, fpart;
    int i, ipart;
    asig_sample *car = self->scratch;
    asig_sample *rat = self->scratch + (size_t)self->base.bufsize * 1;
    asig_sample *ind1 = self->scratch + (size_t)self->base.bufsize * 2;
    asig_sample *ind2 = self->scratch + (size_t)self->base.bufsize * 3;

    if ((self->car_stream != NULL) == 0)
    {
        asig_sample tmpcar = self->car;

        for (i = 0; i < self->base.bufsize; i++)
        {
            car[i] = tmpcar;
        }
    }
    else
    {
        const asig_sample *tmpcar = self->car_stream->data;

        for (i = 0; i < self->base.bufsize; i++)
        {
            car[i] = tmpcar[i];
        }
    }

    if ((self->ratio_stream != NULL) == 0)
    {
        asig_sample tmprat = self->ratio;

        for (i = 0; i < self->base.bufsize; i++)
        {
            rat[i] = tmprat;
        }
    }
    else
    {
        const asig_sample *tmprat = self->ratio_stream->data;

        for (i = 0; i < self->base.bufsize; i++)
        {
            rat[i] = tmprat[i];
        }
    }

    if ((self->ind1_stream != NULL) == 0)
    {
        asig_sample tmpind1 = self->ind1;

        for (i = 0; i < self->base.bufsize; i++)
        {
            ind1[i] = tmpind1;
        }
    }
    else
    {
        const asig_sample *tmpind1 = self->ind1_stream->data;

        for (i = 0; i < self->base.bufsize; i++)
        {
            ind1[i] = tmpind1[i];
        }
    }

    if ((self->ind2_stream != NULL) == 0)
    {
        asig_sample tmpind2 = self->ind2;

        for (i = 0; i < self->base.bufsize; i++)
        {
            ind2[i] = tmpind2;
        }
    }
    else
    {
        const asig_sample *tmpind2 = self->ind2_stream->data;

        for (i = 0; i < self->base.bufsize; i++)
        {
            ind2[i] = tmpind2[i];
        }
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        car_amp = car[i] * ind1[i];
        mod_freq = car[i] * rat[i];
        mod_amp = mod_freq * ind2[i];
        mod_delta = (mod_freq + self->car_val * car_amp) * self->scale_factor;
        self->pointer_pos_mod = Sine_clip(self->pointer_pos_mod);
        ipart = oscillator_int(self->pointer_pos_mod);
        fpart = self->pointer_pos_mod - ipart;
        mod_val = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * fpart;
        self->pointer_pos_mod += mod_delta;

        car_freq = car[i] + (mod_val * mod_amp);
        car_delta = car_freq * self->scale_factor;
        self->pointer_pos_car = Sine_clip(self->pointer_pos_car);
        ipart = oscillator_int(self->pointer_pos_car);
        fpart = self->pointer_pos_car - ipart;
        self->car_val = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * fpart;
        self->pointer_pos_car += car_delta;
        self->base.data[i] = (self->car_val + mod_val) * 0.5;
    }
}

static void select_mode(asig_cross_fm *self)
{
    self->process = cross_fm_readframes;
}

static void process_callback(void *object)
{
    asig_cross_fm_process(object);
}

asig_status asig_cross_fm_init(asig_cross_fm *self, double sample_rate, int frames, const asig_allocator *allocator)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    if ((size_t)frames > SIZE_MAX / (4 * sizeof(asig_sample)))
    {
        asig_cross_fm_destroy(self);

        return ASIG_INVALID_ARGUMENT;
    }

    self->scratch = self->base.allocator.alloc(
        self->base.allocator.context,
        (size_t)frames * 4 * sizeof(asig_sample)
    );
    if (!self->scratch)
    {
        asig_cross_fm_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    self->car = 100;
    self->ratio = 0.5;
    self->ind1 = 2;
    self->ind2 = 2;
    self->pointer_pos_car = self->pointer_pos_mod = 0.;
    self->car_val = 0.;
    self->scale_factor = 512.0 / self->base.sr;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_cross_fm_init_from_server(
    asig_cross_fm *self,
    const asig_server *server,
    const asig_allocator *allocator
)
{
    return asig_cross_fm_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_cross_fm_process(asig_cross_fm *self)
{
    self->process(self);

    self->base.postprocess(&self->base);
}

void asig_cross_fm_destroy(asig_cross_fm *self)
{
    if (!self)
    {
        return;
    }

    if (self->scratch)
    {
        self->base.allocator.free(self->base.allocator.context, self->scratch);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_cross_fm_set_car(asig_cross_fm *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->car = value;
    self->car_stream = source;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_cross_fm_set_ratio(asig_cross_fm *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->ratio = value;
    self->ratio_stream = source;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_cross_fm_set_ind1(asig_cross_fm *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->ind1 = value;
    self->ind1_stream = source;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_cross_fm_set_ind2(asig_cross_fm *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->ind2 = value;
    self->ind2_stream = source;
    select_mode(self);

    return ASIG_OK;
}
