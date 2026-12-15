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

#include "sine_loop.h"
#include "oscillator_internal.h"

static void sine_loop_readframes_ii(asig_sine_loop *self)
{
    asig_sample inc, fr, feed, pos;
    int i, ipart;

    fr = self->freq;
    feed = _clip(self->feedback) * 512;
    inc = fr * 512 / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->pointer_pos = Sine_clip(self->pointer_pos);
        pos = Sine_clip(self->pointer_pos + self->last_value * feed);
        ipart = oscillator_int(pos);
        self->base.data[i] = self->last_value = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * (pos - ipart);
        self->pointer_pos += inc;
    }
}

static void sine_loop_readframes_ai(asig_sine_loop *self)
{
    asig_sample inc, feed, pos, fac;
    int i, ipart;

    const asig_sample *fr = self->freq_stream->data;
    feed = _clip(self->feedback) * 512;

    fac = 512 / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        inc = fr[i] * fac;
        self->pointer_pos = Sine_clip(self->pointer_pos);
        pos = Sine_clip(self->pointer_pos + self->last_value * feed);
        ipart = oscillator_int(pos);
        self->base.data[i] = self->last_value = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * (pos - ipart);
        self->pointer_pos += inc;
    }
}

static void sine_loop_readframes_ia(asig_sine_loop *self)
{
    asig_sample inc, fr, feed, pos;
    int i, ipart;

    fr = self->freq;
    const asig_sample *fd = self->feedback_stream->data;
    inc = fr * 512 / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        feed = _clip(fd[i]) * 512;
        self->pointer_pos = Sine_clip(self->pointer_pos);
        pos = Sine_clip(self->pointer_pos + self->last_value * feed);
        ipart = oscillator_int(pos);
        self->base.data[i] = self->last_value = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * (pos - ipart);
        self->pointer_pos += inc;
    }
}

static void sine_loop_readframes_aa(asig_sine_loop *self)
{
    asig_sample inc, feed, pos, fac;
    int i, ipart;

    const asig_sample *fr = self->freq_stream->data;
    const asig_sample *fd = self->feedback_stream->data;

    fac = 512 / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        inc = fr[i] * fac;
        feed = _clip(fd[i]) * 512;
        self->pointer_pos = Sine_clip(self->pointer_pos);
        pos = Sine_clip(self->pointer_pos + self->last_value * feed);
        ipart = oscillator_int(pos);
        self->base.data[i] = self->last_value = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * (pos - ipart);
        self->pointer_pos += inc;
    }
}

static void select_mode(asig_sine_loop *self)
{
    if (self->freq_stream == NULL && self->feedback_stream == NULL)
    {
        self->process = sine_loop_readframes_ii;
    }

    if (self->freq_stream != NULL && self->feedback_stream == NULL)
    {
        self->process = sine_loop_readframes_ai;
    }

    if (self->freq_stream == NULL && self->feedback_stream != NULL)
    {
        self->process = sine_loop_readframes_ia;
    }

    if (self->freq_stream != NULL && self->feedback_stream != NULL)
    {
        self->process = sine_loop_readframes_aa;
    }

}

static void process_callback(void *object)
{
    asig_sine_loop_process(object);
}

asig_status asig_sine_loop_init(asig_sine_loop *self, double sample_rate, int frames, const asig_allocator *allocator)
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
    self->feedback = 0.0;
    self->pointer_pos = self->last_value = 0.;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_sine_loop_init_from_server(
    asig_sine_loop *self,
    const asig_server *server,
    const asig_allocator *allocator
)
{
    return asig_sine_loop_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_sine_loop_process(asig_sine_loop *self)
{
    self->process(self);

    self->base.postprocess(&self->base);
}

void asig_sine_loop_destroy(asig_sine_loop *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_sine_loop_set_freq(asig_sine_loop *self, double value, const asig_stream *source)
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

asig_status asig_sine_loop_set_feedback(asig_sine_loop *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->feedback = value;
    self->feedback_stream = source;
    select_mode(self);

    return ASIG_OK;
}
