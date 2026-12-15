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

#include "pointer2.h"
#include "oscillator_internal.h"

static void pointer2_readframes_a(asig_pointer2 *self)
{
    int i;
    asig_sample fpart, phdiff, c, fr;
    double ph;
    ptrdiff_t ipart;
    asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;
    double tableSr = self->table->sampling_rate;

    const asig_sample *pha = self->index_stream->data;

    if (!self->autosmooth)
    {
        for (i = 0; i < self->base.bufsize; i++)
        {
            ph = Osc_clip(pha[i] * size, size);
            ipart = oscillator_offset(ph);
            fpart = ph - ipart;
            self->y1 = self->y2 = self->base.data[i] = (*self->interp_func_ptr)(tablelist, ipart, fpart, size);
        }
    }
    else
    {
        for (i = 0; i < self->base.bufsize; i++)
        {
            ph = Osc_clip(pha[i] * size, size);
            ipart = oscillator_offset(ph);
            fpart = ph - ipart;
            self->base.data[i] = (*self->interp_func_ptr)(tablelist, ipart, fpart, size);
            phdiff = fabs(ph - self->last_ph);
            self->last_ph = ph;

            if (phdiff < 1)
            {
                fr = phdiff * tableSr * 0.45;
                c = MYEXP(self->m_two_pi_over_sr * fr);
                self->y1 = self->base.data[i] + (self->y1 - self->base.data[i]) * c;
                self->base.data[i] = self->y2 = self->y1 + (self->y2 - self->y1) * c;
            }
            else
            {
                self->y1 = self->y2 = self->base.data[i];
            }

        }
    }
}

static void select_mode(asig_pointer2 *self)
{
    self->process = pointer2_readframes_a;
}

static void process_callback(void *object)
{
    asig_pointer2_process(object);
}

asig_status asig_pointer2_init(
    asig_pointer2 *self,
    double sample_rate,
    int frames,
    const asig_table *table,
    const asig_stream *index_stream,
    int interp,
    int autosmooth,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!oscillator_table_valid(table) || !asig_stream_is_valid(index_stream, frames) || interp < 0 || interp > 4)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->table = table;
    self->index_stream = index_stream;
    self->y1 = self->y2 = self->last_ph = 0.0;
    self->m_two_pi_over_sr = -TWOPI / self->base.sr;
    asig_pointer2_set_interp(self, interp);
    self->autosmooth = autosmooth;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_pointer2_init_from_server(
    asig_pointer2 *self,
    const asig_server *server,
    const asig_table *table,
    const asig_stream *index_stream,
    int interp,
    int autosmooth,
    const asig_allocator *allocator
)
{
    return asig_pointer2_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        table,
        index_stream,
        interp,
        autosmooth,
        allocator
    );
}

void asig_pointer2_process(asig_pointer2 *self)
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

void asig_pointer2_destroy(asig_pointer2 *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_pointer2_set_table(asig_pointer2 *self, const asig_table *table)
{
    if (!self || !self->base.data || !oscillator_table_valid(table))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->table = table;

    return ASIG_OK;
}

asig_status asig_pointer2_set_index(asig_pointer2 *self, const asig_stream *source)
{
    if (!self || !self->base.data || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->index_stream = source;

    return ASIG_OK;
}

asig_status asig_pointer2_set_interp(asig_pointer2 *self, int value)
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

asig_status asig_pointer2_set_autosmooth(asig_pointer2 *self, int value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->autosmooth = value;
    select_mode(self);

    return ASIG_OK;
}
