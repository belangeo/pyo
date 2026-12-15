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

#include "rc_osc.h"
#include "oscillator_internal.h"

static void rc_osc_readframes_ii(asig_rc_osc *self)
{
    asig_sample fr, sh, inc, down_phase, up_phase;
    int i;

    fr = self->freq;
    sh = _clip(self->sharp);
    sh = sh * sh * 99.0 + 1.0;
    inc = fr * 2 / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (self->pointer_pos < 1)
        {
            down_phase = 1.0 - self->pointer_pos;
            up_phase = 1.0;
        }
        else
        {
            down_phase = 0.0;
            up_phase = 2.0 - self->pointer_pos;
        }

        self->base.data[i] = ( (1.0 - MYPOW(down_phase, sh)) + (MYPOW(up_phase, sh)) ) * 2.0 - 3.0;
        self->pointer_pos += inc;

        if (self->pointer_pos < 0)
        {
            self->pointer_pos += 2.0;
        }
        else if (self->pointer_pos >= 2)
        {
            self->pointer_pos -= 2.0;
        }

    }
}

static void rc_osc_readframes_ai(asig_rc_osc *self)
{
    asig_sample sh, down_phase, up_phase, twoOverSr;
    int i;

    const asig_sample *fr = self->freq_stream->data;
    sh = _clip(self->sharp);
    sh = sh * sh * 99.0 + 1.0;

    twoOverSr = 2.0 / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (self->pointer_pos < 1)
        {
            down_phase = 1.0 - self->pointer_pos;
            up_phase = 1.0;
        }
        else
        {
            down_phase = 0.0;
            up_phase = 2.0 - self->pointer_pos;
        }

        self->base.data[i] = ( (1.0 - MYPOW(down_phase, sh)) + (MYPOW(up_phase, sh)) ) * 2.0 - 3.0;
        self->pointer_pos += fr[i] * twoOverSr;

        if (self->pointer_pos < 0)
        {
            self->pointer_pos += 2.0;
        }
        else if (self->pointer_pos >= 2)
        {
            self->pointer_pos -= 2.0;
        }

    }
}

static void rc_osc_readframes_ia(asig_rc_osc *self)
{
    asig_sample fr, sh, inc, down_phase, up_phase;
    int i;

    fr = self->freq;
    const asig_sample *sharp = self->sharp_stream->data;
    inc = fr * 2 / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        sh = _clip(sharp[i]);
        sh = sh * sh * 99.0 + 1.0;

        if (self->pointer_pos < 1)
        {
            down_phase = 1.0 - self->pointer_pos;
            up_phase = 1.0;
        }
        else
        {
            down_phase = 0.0;
            up_phase = 2.0 - self->pointer_pos;
        }

        self->base.data[i] = ( (1.0 - MYPOW(down_phase, sh)) + (MYPOW(up_phase, sh)) ) * 2.0 - 3.0;
        self->pointer_pos += inc;

        if (self->pointer_pos < 0)
        {
            self->pointer_pos += 2.0;
        }
        else if (self->pointer_pos >= 2)
        {
            self->pointer_pos -= 2.0;
        }

    }
}

static void rc_osc_readframes_aa(asig_rc_osc *self)
{
    asig_sample sh, down_phase, up_phase, twoOverSr;
    int i;

    const asig_sample *fr = self->freq_stream->data;
    const asig_sample *sharp = self->sharp_stream->data;

    twoOverSr = 2.0 / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        sh = _clip(sharp[i]);
        sh = sh * sh * 99.0 + 1.0;

        if (self->pointer_pos < 1)
        {
            down_phase = 1.0 - self->pointer_pos;
            up_phase = 1.0;
        }
        else
        {
            down_phase = 0.0;
            up_phase = 2.0 - self->pointer_pos;
        }

        self->base.data[i] = ( (1.0 - MYPOW(down_phase, sh)) + (MYPOW(up_phase, sh)) ) * 2.0 - 3.0;
        self->pointer_pos += fr[i] * twoOverSr;

        if (self->pointer_pos < 0)
        {
            self->pointer_pos += 2.0;
        }
        else if (self->pointer_pos >= 2)
        {
            self->pointer_pos -= 2.0;
        }

    }
}

static void select_mode(asig_rc_osc *self)
{
    if (self->freq_stream == NULL && self->sharp_stream == NULL)
    {
        self->process = rc_osc_readframes_ii;
    }

    if (self->freq_stream != NULL && self->sharp_stream == NULL)
    {
        self->process = rc_osc_readframes_ai;
    }

    if (self->freq_stream == NULL && self->sharp_stream != NULL)
    {
        self->process = rc_osc_readframes_ia;
    }

    if (self->freq_stream != NULL && self->sharp_stream != NULL)
    {
        self->process = rc_osc_readframes_aa;
    }

}

static void process_callback(void *object)
{
    asig_rc_osc_process(object);
}

asig_status asig_rc_osc_init(asig_rc_osc *self, double sample_rate, int frames, const asig_allocator *allocator)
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

    self->freq = 100;
    self->sharp = 0.25;
    self->pointer_pos = 0.;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_rc_osc_init_from_server(asig_rc_osc *self, const asig_server *server, const asig_allocator *allocator)
{
    return asig_rc_osc_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_rc_osc_process(asig_rc_osc *self)
{
    self->process(self);

    self->base.postprocess(&self->base);
}

void asig_rc_osc_destroy(asig_rc_osc *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_rc_osc_set_freq(asig_rc_osc *self, double value, const asig_stream *source)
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

asig_status asig_rc_osc_set_sharp(asig_rc_osc *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->sharp = value;
    self->sharp_stream = source;
    select_mode(self);

    return ASIG_OK;
}

void asig_rc_osc_reset(asig_rc_osc *self)
{
    self->pointer_pos = 0.0;

}
