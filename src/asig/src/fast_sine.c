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

#include "fast_sine.h"
#include "oscillator_internal.h"

static void fast_sine_readframes_low_i(asig_fast_sine *self)
{
    int i;
    asig_sample inc, fr, pos, b, c;

    fr = self->freq;
    inc = fr * self->two_pi_on_sr;

    pos = self->pointer_pos;
    b = self->b;
    c = self->c;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (pos > PI)
        {
            pos -= TWOPI;
        }

        self->base.data[i] = b * pos + c * pos * MYFABS(pos);
        pos += inc;
    }

    self->pointer_pos = pos;
}

static void fast_sine_readframes_low_a(asig_fast_sine *self)
{
    int i;
    asig_sample pos, b, c;

    const asig_sample *fr = self->freq_stream->data;

    pos = self->pointer_pos;
    b = self->b;
    c = self->c;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (pos > PI)
        {
            pos -= TWOPI;
        }

        self->base.data[i] = b * pos + c * pos * MYFABS(pos);
        pos += fr[i] * self->two_pi_on_sr;
    }

    self->pointer_pos = pos;
}

static void fast_sine_readframes_high_i(asig_fast_sine *self)
{
    int i;
    asig_sample inc, fr, pos, b, c, y;

    fr = self->freq;
    inc = fr * self->two_pi_on_sr;

    pos = self->pointer_pos;
    b = self->b;
    c = self->c;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (pos > PI)
        {
            pos -= TWOPI;
        }

        y = b * pos + c * pos * MYFABS(pos);
        self->base.data[i] = y + (y * MYFABS(y) - y) * 0.218;
        pos += inc;
    }

    self->pointer_pos = pos;
}

static void fast_sine_readframes_high_a(asig_fast_sine *self)
{
    int i;
    asig_sample pos, b, c, y;

    const asig_sample *fr = self->freq_stream->data;

    pos = self->pointer_pos;
    b = self->b;
    c = self->c;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (pos > PI)
        {
            pos -= TWOPI;
        }

        y = b * pos + c * pos * MYFABS(pos);
        self->base.data[i] = y + (y * MYFABS(y) - y) * 0.218;
        pos += fr[i] * self->two_pi_on_sr;
    }

    self->pointer_pos = pos;
}

static void select_mode(asig_fast_sine *self)
{
    self->process = self->quality ? (self->freq_stream ? fast_sine_readframes_high_a : fast_sine_readframes_high_i) :
        (self->freq_stream ? fast_sine_readframes_low_a : fast_sine_readframes_low_i);
}

static void process_callback(void *object)
{
    asig_fast_sine_process(object);
}

asig_status asig_fast_sine_init(
    asig_fast_sine *self,
    double sample_rate,
    int frames,
    asig_sample initphase,
    int quality,
    const asig_allocator *allocator
)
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

    self->freq = 1000;
    self->two_pi_on_sr = TWOPI / self->base.sr;
    self->b = 4.0 / PI;
    self->c = -4.0 / (PI * PI);
    self->initphase = initphase < 0 ? 0 : initphase > 1 ? 1 : initphase;
    self->pointer_pos = self->initphase * TWOPI;
    self->quality = quality < 0 ? 0 : quality > 1 ? 1 : quality;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_fast_sine_init_from_server(
    asig_fast_sine *self,
    const asig_server *server,
    asig_sample initphase,
    int quality,
    const asig_allocator *allocator
)
{
    return asig_fast_sine_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        initphase,
        quality,
        allocator
    );
}

void asig_fast_sine_process(asig_fast_sine *self)
{
    self->process(self);

    self->base.postprocess(&self->base);
}

void asig_fast_sine_destroy(asig_fast_sine *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_fast_sine_set_freq(asig_fast_sine *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = value;
    self->freq_stream = source;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_fast_sine_set_quality(asig_fast_sine *self, int value)
{
    if (!self || !self->base.data || value < 0 || value > 1)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->quality = value;
    select_mode(self);

    return ASIG_OK;
}

void asig_fast_sine_reset(asig_fast_sine *self)
{
    self->pointer_pos = self->initphase * TWOPI;

}
