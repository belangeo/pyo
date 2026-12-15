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

#include "osc_trig.h"
#include "oscillator_internal.h"

static void osc_trig_readframes_ii(asig_osc_trig *self)
{
    int i;
    asig_sample fr, ph, fpart;
    double inc, pos;
    ptrdiff_t ipart;
    asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;

    fr = self->freq;
    ph = self->phase;
    const asig_sample *tr = self->trig_stream->data;
    inc = fr * size / self->base.sr;

    ph *= size;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (tr[i] == 1)
        {
            self->pointer_pos = 0.0;
        }
        else
        {
            self->pointer_pos += inc;
            self->pointer_pos = Osc_clip(self->pointer_pos, size);
        }

        pos = self->pointer_pos + ph;

        if (pos >= size)
        {
            pos -= size;
        }

        pos = Osc_clip(pos, size);
        ipart = oscillator_offset(pos);
        fpart = pos - ipart;
        self->base.data[i] = (*self->interp_func_ptr)(tablelist, ipart, fpart, size);
    }
}

static void osc_trig_readframes_ai(asig_osc_trig *self)
{
    int i;
    asig_sample ph, fpart, sizeOnSr;
    double inc, pos;
    ptrdiff_t ipart;
    asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;

    const asig_sample *fr = self->freq_stream->data;
    ph = self->phase;
    const asig_sample *tr = self->trig_stream->data;
    ph *= size;

    sizeOnSr = size / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        inc = fr[i] * sizeOnSr;

        if (tr[i] == 1)
        {
            self->pointer_pos = 0.0;
        }
        else
        {
            self->pointer_pos += inc;
            self->pointer_pos = Osc_clip(self->pointer_pos, size);
        }

        pos = self->pointer_pos + ph;

        if (pos >= size)
        {
            pos -= size;
        }

        pos = Osc_clip(pos, size);
        ipart = oscillator_offset(pos);
        fpart = pos - ipart;
        self->base.data[i] = (*self->interp_func_ptr)(tablelist, ipart, fpart, size);
    }
}

static void osc_trig_readframes_ia(asig_osc_trig *self)
{
    int i;
    asig_sample fr, pha, fpart;
    double inc, pos;
    ptrdiff_t ipart;
    asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;

    fr = self->freq;
    const asig_sample *ph = self->phase_stream->data;
    const asig_sample *tr = self->trig_stream->data;
    inc = fr * size / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        pha = ph[i] * size;

        if (tr[i] == 1)
        {
            self->pointer_pos = 0.0;
        }
        else
        {
            self->pointer_pos += inc;
            self->pointer_pos = Osc_clip(self->pointer_pos, size);
        }

        pos = self->pointer_pos + pha;

        if (pos >= size)
        {
            pos -= size;
        }

        pos = Osc_clip(pos, size);
        ipart = oscillator_offset(pos);
        fpart = pos - ipart;
        self->base.data[i] = (*self->interp_func_ptr)(tablelist, ipart, fpart, size);
    }
}

static void osc_trig_readframes_aa(asig_osc_trig *self)
{
    int i;
    asig_sample pha, fpart, sizeOnSr;
    double inc, pos;
    ptrdiff_t ipart;
    asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;

    const asig_sample *fr = self->freq_stream->data;
    const asig_sample *ph = self->phase_stream->data;
    const asig_sample *tr = self->trig_stream->data;

    sizeOnSr = size / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        inc = fr[i] * sizeOnSr;
        pha = ph[i] * size;

        if (tr[i] == 1)
        {
            self->pointer_pos = 0.0;
        }
        else
        {
            self->pointer_pos += inc;
            self->pointer_pos = Osc_clip(self->pointer_pos, size);
        }

        pos = self->pointer_pos + pha;

        if (pos >= size)
        {
            pos -= size;
        }

        pos = Osc_clip(pos, size);
        ipart = oscillator_offset(pos);
        fpart = pos - ipart;
        self->base.data[i] = (*self->interp_func_ptr)(tablelist, ipart, fpart, size);
    }
}

static void select_mode(asig_osc_trig *self)
{
    if (self->freq_stream == NULL && self->phase_stream == NULL)
    {
        self->process = osc_trig_readframes_ii;
    }

    if (self->freq_stream != NULL && self->phase_stream == NULL)
    {
        self->process = osc_trig_readframes_ai;
    }

    if (self->freq_stream == NULL && self->phase_stream != NULL)
    {
        self->process = osc_trig_readframes_ia;
    }

    if (self->freq_stream != NULL && self->phase_stream != NULL)
    {
        self->process = osc_trig_readframes_aa;
    }

}

static void process_callback(void *object)
{
    asig_osc_trig_process(object);
}

asig_status asig_osc_trig_init(
    asig_osc_trig *self,
    double sample_rate,
    int frames,
    const asig_table *table,
    const asig_stream *trig_stream,
    int interp,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!oscillator_table_valid(table) || !asig_stream_is_valid(trig_stream, frames) || interp < 0 || interp > 4)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->table = table;
    self->trig_stream = trig_stream;
    self->freq = 1000;
    self->phase = 0;
    self->pointer_pos = 0.;
    asig_osc_trig_set_interp(self, interp);
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_osc_trig_init_from_server(
    asig_osc_trig *self,
    const asig_server *server,
    const asig_table *table,
    const asig_stream *trig_stream,
    int interp,
    const asig_allocator *allocator
)
{
    return asig_osc_trig_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        table,
        trig_stream,
        interp,
        allocator
    );
}

void asig_osc_trig_process(asig_osc_trig *self)
{
    if (oscillator_table_valid(self->table))
    {
        self->process(self);
    }
    else
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
    }

    self->base.postprocess(&self->base);
}

void asig_osc_trig_destroy(asig_osc_trig *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_osc_trig_set_table(asig_osc_trig *self, const asig_table *table)
{
    if (!self || !self->base.data || !oscillator_table_valid(table))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->table = table;

    return ASIG_OK;
}

asig_status asig_osc_trig_set_trig(asig_osc_trig *self, const asig_stream *source)
{
    if (!self || !self->base.data || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->trig_stream = source;

    return ASIG_OK;
}

asig_status asig_osc_trig_set_freq(asig_osc_trig *self, double value, const asig_stream *source)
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

asig_status asig_osc_trig_set_phase(asig_osc_trig *self, double value, const asig_stream *source)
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

asig_status asig_osc_trig_set_interp(asig_osc_trig *self, int value)
{
    if (!self || !self->base.data || value < 0 || value > 4)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->interp = value == 0 ? 2 : value;
    self->interp_func_ptr = self->interp == 1 ? asig_interpolate_nointerp :
        self->interp == 2 ? asig_interpolate_linear :
        self->interp == 3 ? asig_interpolate_cosine : asig_interpolate_cubic;

    return ASIG_OK;
}

void asig_osc_trig_reset(asig_osc_trig *self)
{
    self->pointer_pos = 0.0;

}
