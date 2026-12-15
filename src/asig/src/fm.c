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

#include "fm.h"
#include "oscillator_internal.h"

static void fm_readframes_iii(asig_fm *self)
{
    asig_sample mod_freq, mod_amp, mod_delta, mod_val, car_freq, car_delta, fpart;
    int i, ipart;

    asig_sample car = self->car;
    asig_sample rat = self->ratio;
    asig_sample ind = self->index;

    mod_freq = car * rat;
    mod_amp = mod_freq * ind;
    mod_delta = mod_freq * self->scale_factor;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->pointer_pos_mod = Sine_clip(self->pointer_pos_mod);
        ipart = oscillator_int(self->pointer_pos_mod);
        fpart = self->pointer_pos_mod - ipart;
        mod_val = mod_amp * (SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * fpart);
        self->pointer_pos_mod += mod_delta;

        car_freq = car + mod_val;
        car_delta = car_freq * self->scale_factor;
        self->pointer_pos_car = Sine_clip(self->pointer_pos_car);
        ipart = oscillator_int(self->pointer_pos_car);
        fpart = self->pointer_pos_car - ipart;
        self->base.data[i] = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * fpart;
        self->pointer_pos_car += car_delta;
    }
}

static void fm_readframes_aii(asig_fm *self)
{
    asig_sample mod_freq, mod_amp, mod_delta, mod_val, car_freq, car_delta, fpart;
    int i, ipart;

    const asig_sample *car = self->car_stream->data;
    asig_sample rat = self->ratio;
    asig_sample ind = self->index;

    for (i = 0; i < self->base.bufsize; i++)
    {
        mod_freq = car[i] * rat;
        mod_amp = mod_freq * ind;
        mod_delta = mod_freq * self->scale_factor;
        self->pointer_pos_mod = Sine_clip(self->pointer_pos_mod);
        ipart = oscillator_int(self->pointer_pos_mod);
        fpart = self->pointer_pos_mod - ipart;
        mod_val = mod_amp * (SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * fpart);
        self->pointer_pos_mod += mod_delta;

        car_freq = car[i] + mod_val;
        car_delta = car_freq * self->scale_factor;
        self->pointer_pos_car = Sine_clip(self->pointer_pos_car);
        ipart = oscillator_int(self->pointer_pos_car);
        fpart = self->pointer_pos_car - ipart;
        self->base.data[i] = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * fpart;
        self->pointer_pos_car += car_delta;
    }
}

static void fm_readframes_iai(asig_fm *self)
{
    asig_sample mod_freq, mod_amp, mod_delta, mod_val, car_freq, car_delta, fpart;
    int i, ipart;

    asig_sample car = self->car;
    const asig_sample *rat = self->ratio_stream->data;
    asig_sample ind = self->index;

    for (i = 0; i < self->base.bufsize; i++)
    {
        mod_freq = car * rat[i];
        mod_amp = mod_freq * ind;
        mod_delta = mod_freq * self->scale_factor;
        self->pointer_pos_mod = Sine_clip(self->pointer_pos_mod);
        ipart = oscillator_int(self->pointer_pos_mod);
        fpart = self->pointer_pos_mod - ipart;
        mod_val = mod_amp * (SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * fpart);
        self->pointer_pos_mod += mod_delta;

        car_freq = car + mod_val;
        car_delta = car_freq * self->scale_factor;
        self->pointer_pos_car = Sine_clip(self->pointer_pos_car);
        ipart = oscillator_int(self->pointer_pos_car);
        fpart = self->pointer_pos_car - ipart;
        self->base.data[i] = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * fpart;
        self->pointer_pos_car += car_delta;
    }
}

static void fm_readframes_aai(asig_fm *self)
{
    asig_sample mod_freq, mod_amp, mod_delta, mod_val, car_freq, car_delta, fpart;
    int i, ipart;

    const asig_sample *car = self->car_stream->data;
    const asig_sample *rat = self->ratio_stream->data;
    asig_sample ind = self->index;

    for (i = 0; i < self->base.bufsize; i++)
    {
        mod_freq = car[i] * rat[i];
        mod_amp = mod_freq * ind;
        mod_delta = mod_freq * self->scale_factor;
        self->pointer_pos_mod = Sine_clip(self->pointer_pos_mod);
        ipart = oscillator_int(self->pointer_pos_mod);
        fpart = self->pointer_pos_mod - ipart;
        mod_val = mod_amp * (SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * fpart);
        self->pointer_pos_mod += mod_delta;

        car_freq = car[i] + mod_val;
        car_delta = car_freq * self->scale_factor;
        self->pointer_pos_car = Sine_clip(self->pointer_pos_car);
        ipart = oscillator_int(self->pointer_pos_car);
        fpart = self->pointer_pos_car - ipart;
        self->base.data[i] = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * fpart;
        self->pointer_pos_car += car_delta;
    }
}

static void fm_readframes_iia(asig_fm *self)
{
    asig_sample mod_freq, mod_amp, mod_delta, mod_val, car_freq, car_delta, fpart;
    int i, ipart;

    asig_sample car = self->car;
    asig_sample rat = self->ratio;
    const asig_sample *ind = self->index_stream->data;

    mod_freq = car * rat;
    mod_delta = mod_freq * self->scale_factor;

    for (i = 0; i < self->base.bufsize; i++)
    {
        mod_amp = mod_freq * ind[i];
        self->pointer_pos_mod = Sine_clip(self->pointer_pos_mod);
        ipart = oscillator_int(self->pointer_pos_mod);
        fpart = self->pointer_pos_mod - ipart;
        mod_val = mod_amp * (SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * fpart);
        self->pointer_pos_mod += mod_delta;

        car_freq = car + mod_val;
        car_delta = car_freq * self->scale_factor;
        self->pointer_pos_car = Sine_clip(self->pointer_pos_car);
        ipart = oscillator_int(self->pointer_pos_car);
        fpart = self->pointer_pos_car - ipart;
        self->base.data[i] = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * fpart;
        self->pointer_pos_car += car_delta;
    }
}

static void fm_readframes_aia(asig_fm *self)
{
    asig_sample mod_freq, mod_amp, mod_delta, mod_val, car_freq, car_delta, fpart;
    int i, ipart;

    const asig_sample *car = self->car_stream->data;
    asig_sample rat = self->ratio;
    const asig_sample *ind = self->index_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        mod_freq = car[i] * rat;
        mod_amp = mod_freq * ind[i];
        mod_delta = mod_freq * self->scale_factor;
        self->pointer_pos_mod = Sine_clip(self->pointer_pos_mod);
        ipart = oscillator_int(self->pointer_pos_mod);
        fpart = self->pointer_pos_mod - ipart;
        mod_val = mod_amp * (SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * fpart);
        self->pointer_pos_mod += mod_delta;

        car_freq = car[i] + mod_val;
        car_delta = car_freq * self->scale_factor;
        self->pointer_pos_car = Sine_clip(self->pointer_pos_car);
        ipart = oscillator_int(self->pointer_pos_car);
        fpart = self->pointer_pos_car - ipart;
        self->base.data[i] = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * fpart;
        self->pointer_pos_car += car_delta;
    }
}

static void fm_readframes_iaa(asig_fm *self)
{
    asig_sample mod_freq, mod_amp, mod_delta, mod_val, car_freq, car_delta, fpart;
    int i, ipart;

    asig_sample car = self->car;
    const asig_sample *rat = self->ratio_stream->data;
    const asig_sample *ind = self->index_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        mod_freq = car * rat[i];
        mod_amp = mod_freq * ind[i];
        mod_delta = mod_freq * self->scale_factor;
        self->pointer_pos_mod = Sine_clip(self->pointer_pos_mod);
        ipart = oscillator_int(self->pointer_pos_mod);
        fpart = self->pointer_pos_mod - ipart;
        mod_val = mod_amp * (SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * fpart);
        self->pointer_pos_mod += mod_delta;

        car_freq = car + mod_val;
        car_delta = car_freq * self->scale_factor;
        self->pointer_pos_car = Sine_clip(self->pointer_pos_car);
        ipart = oscillator_int(self->pointer_pos_car);
        fpart = self->pointer_pos_car - ipart;
        self->base.data[i] = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * fpart;
        self->pointer_pos_car += car_delta;
    }
}

static void fm_readframes_aaa(asig_fm *self)
{
    asig_sample mod_freq, mod_amp, mod_delta, mod_val, car_freq, car_delta, fpart;
    int i, ipart;

    const asig_sample *car = self->car_stream->data;
    const asig_sample *rat = self->ratio_stream->data;
    const asig_sample *ind = self->index_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        mod_freq = car[i] * rat[i];
        mod_amp = mod_freq * ind[i];
        mod_delta = mod_freq * self->scale_factor;
        self->pointer_pos_mod = Sine_clip(self->pointer_pos_mod);
        ipart = oscillator_int(self->pointer_pos_mod);
        fpart = self->pointer_pos_mod - ipart;
        mod_val = mod_amp * (SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * fpart);
        self->pointer_pos_mod += mod_delta;

        car_freq = car[i] + mod_val;
        car_delta = car_freq * self->scale_factor;
        self->pointer_pos_car = Sine_clip(self->pointer_pos_car);
        ipart = oscillator_int(self->pointer_pos_car);
        fpart = self->pointer_pos_car - ipart;
        self->base.data[i] = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * fpart;
        self->pointer_pos_car += car_delta;
    }
}

static void select_mode(asig_fm *self)
{
    if (self->car_stream == NULL && self->ratio_stream == NULL && self->index_stream == NULL)
    {
        self->process = fm_readframes_iii;
    }

    if (self->car_stream != NULL && self->ratio_stream == NULL && self->index_stream == NULL)
    {
        self->process = fm_readframes_aii;
    }

    if (self->car_stream == NULL && self->ratio_stream != NULL && self->index_stream == NULL)
    {
        self->process = fm_readframes_iai;
    }

    if (self->car_stream != NULL && self->ratio_stream != NULL && self->index_stream == NULL)
    {
        self->process = fm_readframes_aai;
    }

    if (self->car_stream == NULL && self->ratio_stream == NULL && self->index_stream != NULL)
    {
        self->process = fm_readframes_iia;
    }

    if (self->car_stream != NULL && self->ratio_stream == NULL && self->index_stream != NULL)
    {
        self->process = fm_readframes_aia;
    }

    if (self->car_stream == NULL && self->ratio_stream != NULL && self->index_stream != NULL)
    {
        self->process = fm_readframes_iaa;
    }

    if (self->car_stream != NULL && self->ratio_stream != NULL && self->index_stream != NULL)
    {
        self->process = fm_readframes_aaa;
    }

}

static void process_callback(void *object)
{
    asig_fm_process(object);
}

asig_status asig_fm_init(asig_fm *self, double sample_rate, int frames, const asig_allocator *allocator)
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

    self->car = 100;
    self->ratio = 0.5;
    self->index = 5;
    self->pointer_pos_car = self->pointer_pos_mod = 0.;
    self->scale_factor = 512.0 / self->base.sr;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_fm_init_from_server(asig_fm *self, const asig_server *server, const asig_allocator *allocator)
{
    return asig_fm_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_fm_process(asig_fm *self)
{
    self->process(self);

    self->base.postprocess(&self->base);
}

void asig_fm_destroy(asig_fm *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_fm_set_car(asig_fm *self, double value, const asig_stream *source)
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

asig_status asig_fm_set_ratio(asig_fm *self, double value, const asig_stream *source)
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

asig_status asig_fm_set_index(asig_fm *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->index = value;
    self->index_stream = source;
    select_mode(self);

    return ASIG_OK;
}
