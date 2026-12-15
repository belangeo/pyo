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

#include "phasor.h"
#include "oscillator_internal.h"

static void phasor_readframes_ii(asig_phasor *self)
{
    asig_sample fr, ph;
    double inc, pos;
    int i;

    fr = self->freq;
    ph = _clip(self->phase);
    inc = fr / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        pos = self->pointer_pos + ph;

        if (pos > 1)
        {
            pos -= 1.0;
        }

        self->base.data[i] = pos;

        self->pointer_pos += inc;

        if (self->pointer_pos < 0)
        {
            self->pointer_pos += 1.0;
        }
        else if (self->pointer_pos >= 1)
        {
            self->pointer_pos -= 1.0;
        }

    }
}

static void phasor_readframes_ai(asig_phasor *self)
{
    asig_sample ph, oneOnSr;
    double inc, pos;
    int i;

    const asig_sample *fr = self->freq_stream->data;
    ph = _clip(self->phase);

    oneOnSr = 1.0 / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        pos = self->pointer_pos + ph;

        if (pos > 1)
        {
            pos -= 1.0;
        }

        self->base.data[i] = pos;

        inc = fr[i] * oneOnSr;
        self->pointer_pos += inc;

        if (self->pointer_pos < 0)
        {
            self->pointer_pos += 1.0;
        }
        else if (self->pointer_pos >= 1)
        {
            self->pointer_pos -= 1.0;
        }

    }
}

static void phasor_readframes_ia(asig_phasor *self)
{
    asig_sample fr, pha;
    double inc, pos;
    int i;

    fr = self->freq;
    const asig_sample *ph = self->phase_stream->data;

    inc = fr / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        pha = _clip(ph[i]);

        pos = self->pointer_pos + pha;

        if (pos > 1)
        {
            pos -= 1.0;
        }

        self->base.data[i] = pos;

        self->pointer_pos += inc;

        if (self->pointer_pos < 0)
        {
            self->pointer_pos += 1.0;
        }
        else if (self->pointer_pos >= 1)
        {
            self->pointer_pos -= 1.0;
        }

    }
}

static void phasor_readframes_aa(asig_phasor *self)
{
    asig_sample pha, oneOnSr;
    double inc, pos;
    int i;

    const asig_sample *fr = self->freq_stream->data;
    const asig_sample *ph = self->phase_stream->data;

    oneOnSr = 1.0 / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        pha = _clip(ph[i]);

        pos = self->pointer_pos + pha;

        if (pos > 1)
        {
            pos -= 1.0;
        }

        self->base.data[i] = pos;

        inc = fr[i] * oneOnSr;
        self->pointer_pos += inc;

        if (self->pointer_pos < 0)
        {
            self->pointer_pos += 1.0;
        }
        else if (self->pointer_pos >= 1)
        {
            self->pointer_pos -= 1.0;
        }

    }
}

static void select_mode(asig_phasor *self)
{
    if (self->freq_stream == NULL && self->phase_stream == NULL)
    {
        self->process = phasor_readframes_ii;
    }

    if (self->freq_stream != NULL && self->phase_stream == NULL)
    {
        self->process = phasor_readframes_ai;
    }

    if (self->freq_stream == NULL && self->phase_stream != NULL)
    {
        self->process = phasor_readframes_ia;
    }

    if (self->freq_stream != NULL && self->phase_stream != NULL)
    {
        self->process = phasor_readframes_aa;
    }

}

static void process_callback(void *object)
{
    asig_phasor_process(object);
}

asig_status asig_phasor_init(asig_phasor *self, double sample_rate, int frames, const asig_allocator *allocator)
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
    self->phase = 0;
    self->pointer_pos = 0.;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_phasor_init_from_server(asig_phasor *self, const asig_server *server, const asig_allocator *allocator)
{
    return asig_phasor_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_phasor_process(asig_phasor *self)
{
    self->process(self);

    self->base.postprocess(&self->base);
}

void asig_phasor_destroy(asig_phasor *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_phasor_set_freq(asig_phasor *self, double value, const asig_stream *source)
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

asig_status asig_phasor_set_phase(asig_phasor *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->phase = value;
    self->phase_stream = source;
    select_mode(self);

    return ASIG_OK;
}

void asig_phasor_reset(asig_phasor *self)
{
    self->pointer_pos = 0.0;

}
