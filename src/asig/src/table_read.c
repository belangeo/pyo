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

#include "table_read.h"
#include "interpolation.h"

#include <math.h>
#include <string.h>

/* Use the selected sample precision for cosine interpolation. */
/* Preserve the public signed TableRead callback signature. */
static asig_sample interpolate_nointerp(asig_sample *buf, ptrdiff_t index, asig_sample frac, ptrdiff_t size)
{
    if (index < 0 || size <= 0)
    {
        return 0;
    }

    return asig_interpolate_nointerp(buf, (size_t)index, frac, (size_t)size);
}

/* Preserve the public signed TableRead callback signature. */
static asig_sample interpolate_linear(asig_sample *buf, ptrdiff_t index, asig_sample frac, ptrdiff_t size)
{
    if (index < 0 || size <= 0)
    {
        return 0;
    }

    return asig_interpolate_linear(buf, (size_t)index, frac, (size_t)size);
}

/* Preserve the public signed TableRead callback signature. */
static asig_sample interpolate_cosine(asig_sample *buf, ptrdiff_t index, asig_sample frac, ptrdiff_t size)
{
    if (index < 0 || size <= 0)
    {
        return 0;
    }

    return asig_interpolate_cosine(buf, (size_t)index, frac, (size_t)size);
}

/* Preserve the public signed TableRead callback signature. */
static asig_sample interpolate_cubic(asig_sample *buf, ptrdiff_t index, asig_sample frac, ptrdiff_t size)
{
    if (index < 0 || size <= 0)
    {
        return 0;
    }

    return asig_interpolate_cubic(buf, (size_t)index, frac, (size_t)size);
}

static void table_read_stop_callback(void *object)
{
    asig_table_read_stop(object);
}

static void table_read_callback(void *object)
{
    asig_table_read_process(object);
}

asig_status asig_table_read_init(
    asig_table_read *self,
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

    memset(self, 0, sizeof(*self));
    if (!table || !table->data || !asig_table_size_is_valid(table->size))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, allocator, table_read_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->triggers = self->base.allocator.alloc(self->base.allocator.context, (size_t)frames * sizeof(asig_sample));
    if (!self->triggers)
    {
        asig_table_read_destroy(self);
        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->triggers, 0, (size_t)frames * sizeof(asig_sample));
    for (int i = 0; i < frames; i++)
    {
        self->base.data[i] = table->data[0];
    }

    self->base.stream.on_duration = table_read_stop_callback;
    self->table = table;
    self->freq = 1;
    asig_table_read_set_interp(self, 2);
    self->init = 1;
    return ASIG_OK;
}

asig_status asig_table_read_init_from_server(
    asig_table_read *self,
    const asig_server *server,
    const asig_table *table,
    const asig_allocator *allocator
)
{
    return asig_table_read_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        table,
        allocator
    );
}

void asig_table_read_destroy(asig_table_read *self)
{
    if (!self)
    {
        return;
    }

    if (self->triggers)
    {
        self->base.allocator.free(self->base.allocator.context, self->triggers);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_table_read_process(asig_table_read *self)
{
    const asig_table *table = self->table;
    ptrdiff_t size = (ptrdiff_t)table->size;
    asig_sample scalar = (asig_sample)(isfinite(self->freq) ? self->freq : 0);
    asig_sample increment = (asig_sample)(scalar * size / self->base.sr);
    asig_sample size_on_sr = (asig_sample)(size / self->base.sr);
    if (!self->go)
    {
        if (self->base.stream.on_duration)
        {
            self->base.stream.on_duration(self->base.stream.object);
        }
        else
        {
            asig_table_read_stop(self);
        }
    }

    for (int i = 0; i < self->base.bufsize; i++)
    {
        self->triggers[i] = 0;
        if (self->pointer_pos < 0)
        {
            if (!self->init)
            {
                self->triggers[i] = 1;
                if (self->loop == 0)
                {
                    self->go = 0;
                }
            }
            else
            {
                self->init = 0;
            }

            self->pointer_pos = size + self->pointer_pos;
        }
        else if (self->pointer_pos >= size && self->go)
        {
            self->triggers[i] = 1;
            if (self->loop == 1)
            {
                self->pointer_pos -= size;
            }
            else
            {
                self->go = 0;
            }
        }

        if (self->go == 1)
        {
            /* A step or table replacement may cross more than one complete waveform. */
            if (self->pointer_pos < 0 || self->pointer_pos >= size)
            {
                self->pointer_pos = fmod(self->pointer_pos, (double)size);
                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += size;
                }
            }

            ptrdiff_t index = (ptrdiff_t)self->pointer_pos;
            asig_sample fraction = (asig_sample)(self->pointer_pos - index);
            self->last_value = self->base.data[i] = self->interpolate(table->data, index, fraction, size);
        }
        else
        {
            self->base.data[i] = self->keep_last ? self->last_value : 0;
        }

        if (self->freq_stream)
        {
            asig_sample frequency = self->freq_stream->data[i];
            increment = isfinite(frequency) ? frequency * size_on_sr : 0;
        }

        if (isfinite(increment))
        {
            self->pointer_pos += increment;
        }
    }

    self->base.postprocess(&self->base);
}

void asig_table_read_play(asig_table_read *self)
{
    self->pointer_pos = 0;
    self->init = 1;
    self->go = 1;
    asig_object_play(&self->base);
}

void asig_table_read_stop(asig_table_read *self)
{
    self->go = 0;
    asig_stream_stop(&self->base.stream);
    for (int i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = self->keep_last ? self->last_value : 0;
    }
}

asig_status asig_table_read_set_table(asig_table_read *self, const asig_table *table)
{
    if (!self || !table || !table->data || !asig_table_size_is_valid(table->size))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->table = table;
    return ASIG_OK;
}

void asig_table_read_set_freq(asig_table_read *self, double frequency)
{
    self->freq = frequency;
    self->freq_stream = NULL;
}

void asig_table_read_set_freq_stream(asig_table_read *self, const asig_stream *source)
{
    self->freq_stream = source;
}

void asig_table_read_set_loop(asig_table_read *self, int loop)
{
    self->loop = loop;
}

void asig_table_read_set_keep_last(asig_table_read *self, int keep_last)
{
    self->keep_last = keep_last;
}

asig_status asig_table_read_set_interp(asig_table_read *self, int interpolation)
{
    if (interpolation < 0 || interpolation > 4)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->interp = interpolation == 0 ? 2 : interpolation;
    /* Interpolation dispatch is selected only when the mode changes. */
    static asig_table_interp_fn const functions[] = {
        interpolate_linear, interpolate_nointerp, interpolate_linear, interpolate_cosine, interpolate_cubic
    };
    self->interpolate = functions[self->interp];
    return ASIG_OK;
}

void asig_table_read_reset(asig_table_read *self)
{
    self->pointer_pos = 0;
}
