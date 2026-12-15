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

#include "osc_loop.h"
#include "oscillator_internal.h"

static void osc_loop_readframes_ii(asig_osc_loop *self)
{
    int i;
    asig_sample fr, feed, pos, inc;
    ptrdiff_t ipart;
    asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;

    fr = self->freq;
    feed = _clip(self->feedback) * size;
    inc = fr * size / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->pointer_pos += inc;
        self->pointer_pos = Osc_clip(self->pointer_pos, size);
        pos = self->pointer_pos + (self->last_value * feed);

        if (pos >= size)
        {
            pos -= size;
        }
        else if (pos < 0)
        {
            pos += size;
        }

        if (pos < 0 || pos >= size)
        {
            pos = MYFMOD(pos, size);
            if (pos < 0)
            {
                pos += size;
            }

            if (pos >= size)
            {
                pos = 0;
            }

        }

        ipart = oscillator_offset(pos);
        self->base.data[i] = self->last_value = tablelist[ipart] + (tablelist[ipart + 1] - tablelist[ipart]) * (pos - ipart);
    }
}

static void osc_loop_readframes_ai(asig_osc_loop *self)
{
    int i;
    asig_sample inc, feed, pos, sizeOnSr;
    ptrdiff_t ipart;
    asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;

    const asig_sample *fr = self->freq_stream->data;
    feed = _clip(self->feedback) * size;

    sizeOnSr = size / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        inc = fr[i] * sizeOnSr;
        self->pointer_pos += inc;
        self->pointer_pos = Osc_clip(self->pointer_pos, size);
        pos = self->pointer_pos + (self->last_value * feed);

        if (pos >= size)
        {
            pos -= size;
        }
        else if (pos < 0)
        {
            pos += size;
        }

        if (pos < 0 || pos >= size)
        {
            pos = MYFMOD(pos, size);
            if (pos < 0)
            {
                pos += size;
            }

            if (pos >= size)
            {
                pos = 0;
            }

        }

        ipart = oscillator_offset(pos);
        self->base.data[i] = self->last_value = tablelist[ipart] + (tablelist[ipart + 1] - tablelist[ipart]) * (pos - ipart);
    }
}

static void osc_loop_readframes_ia(asig_osc_loop *self)
{
    int i;
    asig_sample fr, feed, pos, inc;
    ptrdiff_t ipart;
    asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;

    fr = self->freq;
    const asig_sample *fd = self->feedback_stream->data;
    inc = fr * size / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        feed = _clip(fd[i]) * size;
        self->pointer_pos += inc;
        self->pointer_pos = Osc_clip(self->pointer_pos, size);
        pos = self->pointer_pos + (self->last_value * feed);

        if (pos >= size)
        {
            pos -= size;
        }
        else if (pos < 0)
        {
            pos += size;
        }

        if (pos < 0 || pos >= size)
        {
            pos = MYFMOD(pos, size);
            if (pos < 0)
            {
                pos += size;
            }

            if (pos >= size)
            {
                pos = 0;
            }

        }

        ipart = oscillator_offset(pos);
        self->base.data[i] = self->last_value = tablelist[ipart] + (tablelist[ipart + 1] - tablelist[ipart]) * (pos - ipart);
    }
}

static void osc_loop_readframes_aa(asig_osc_loop *self)
{
    int i;
    asig_sample inc, feed, pos, sizeOnSr;
    ptrdiff_t ipart;
    asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;

    const asig_sample *fr = self->freq_stream->data;
    const asig_sample *fd = self->feedback_stream->data;

    sizeOnSr = size / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        inc = fr[i] * sizeOnSr;
        feed = _clip(fd[i]) * size;
        self->pointer_pos += inc;
        self->pointer_pos = Osc_clip(self->pointer_pos, size);
        pos = self->pointer_pos + (self->last_value * feed);

        if (pos >= size)
        {
            pos -= size;
        }
        else if (pos < 0)
        {
            pos += size;
        }

        if (pos < 0 || pos >= size)
        {
            pos = MYFMOD(pos, size);
            if (pos < 0)
            {
                pos += size;
            }

            if (pos >= size)
            {
                pos = 0;
            }

        }

        ipart = oscillator_offset(pos);
        self->base.data[i] = self->last_value = tablelist[ipart] + (tablelist[ipart + 1] - tablelist[ipart]) * (pos - ipart);
    }
}

static void select_mode(asig_osc_loop *self)
{
    if (self->freq_stream == NULL && self->feedback_stream == NULL)
    {
        self->process = osc_loop_readframes_ii;
    }

    if (self->freq_stream != NULL && self->feedback_stream == NULL)
    {
        self->process = osc_loop_readframes_ai;
    }

    if (self->freq_stream == NULL && self->feedback_stream != NULL)
    {
        self->process = osc_loop_readframes_ia;
    }

    if (self->freq_stream != NULL && self->feedback_stream != NULL)
    {
        self->process = osc_loop_readframes_aa;
    }

}

static void process_callback(void *object)
{
    asig_osc_loop_process(object);
}

asig_status asig_osc_loop_init(
    asig_osc_loop *self,
    double sample_rate,
    int frames,
    const asig_table *table,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!oscillator_table_valid(table))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->table = table;
    self->freq = 1000;
    self->feedback = 0;
    self->pointer_pos = self->last_value = 0.;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_osc_loop_init_from_server(
    asig_osc_loop *self,
    const asig_server *server,
    const asig_table *table,
    const asig_allocator *allocator
)
{
    return asig_osc_loop_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        table,
        allocator
    );
}

void asig_osc_loop_process(asig_osc_loop *self)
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

void asig_osc_loop_destroy(asig_osc_loop *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_osc_loop_set_table(asig_osc_loop *self, const asig_table *table)
{
    if (!self || !self->base.data || !oscillator_table_valid(table))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->table = table;

    return ASIG_OK;
}

asig_status asig_osc_loop_set_freq(asig_osc_loop *self, double value, const asig_stream *source)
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

asig_status asig_osc_loop_set_feedback(asig_osc_loop *self, double value, const asig_stream *source)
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
