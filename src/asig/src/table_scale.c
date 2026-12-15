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

#include "table_scale.h"
#include "oscillator_internal.h"

static void table_scale_readframes_ii(asig_table_scale *self)
{
    ptrdiff_t i, num;
    asig_sample mul, add;
    asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;
    asig_sample *outlist = self->outtable->data;
    ptrdiff_t osize = self->outtable->size;

    mul = self->base.mul;
    add = self->base.add;

    num = size < osize ? size : osize;
    if ((self->base.mul_stream || self->base.add_stream) && num > self->base.bufsize)
    {
        num = self->base.bufsize;
    }

    for (i = 0; i < num; i++)
    {
        outlist[i] = tablelist[i] * mul + add;
    }
}

static void table_scale_readframes_ai(asig_table_scale *self)
{
    ptrdiff_t i, num;
    asig_sample add;
    asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;
    asig_sample *outlist = self->outtable->data;
    ptrdiff_t osize = self->outtable->size;

    asig_sample *mul = self->base.mul_stream->data;
    add = self->base.add;

    num = size < osize ? size : osize;
    if ((self->base.mul_stream || self->base.add_stream) && num > self->base.bufsize)
    {
        num = self->base.bufsize;
    }

    for (i = 0; i < num; i++)
    {
        outlist[i] = tablelist[i] * mul[i] + add;
    }
}

static void table_scale_readframes_ia(asig_table_scale *self)
{
    ptrdiff_t i, num;
    asig_sample mul;
    asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;
    asig_sample *outlist = self->outtable->data;
    ptrdiff_t osize = self->outtable->size;

    mul = self->base.mul;
    asig_sample *add = self->base.add_stream->data;

    num = size < osize ? size : osize;
    if ((self->base.mul_stream || self->base.add_stream) && num > self->base.bufsize)
    {
        num = self->base.bufsize;
    }

    for (i = 0; i < num; i++)
    {
        outlist[i] = tablelist[i] * mul + add[i];
    }
}

static void table_scale_readframes_aa(asig_table_scale *self)
{
    ptrdiff_t i, num;
    asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;
    asig_sample *outlist = self->outtable->data;
    ptrdiff_t osize = self->outtable->size;

    asig_sample *mul = self->base.mul_stream->data;
    asig_sample *add = self->base.add_stream->data;

    num = size < osize ? size : osize;
    if ((self->base.mul_stream || self->base.add_stream) && num > self->base.bufsize)
    {
        num = self->base.bufsize;
    }

    for (i = 0; i < num; i++)
    {
        outlist[i] = tablelist[i] * mul[i] + add[i];
    }
}

static void select_mode(asig_table_scale *self)
{
    self->process = self->base.mul_stream ? (self->base.add_stream ? table_scale_readframes_aa : table_scale_readframes_ai) :
        (self->base.add_stream ? table_scale_readframes_ia : table_scale_readframes_ii);
}

static void process_callback(void *object)
{
    asig_table_scale_process(object);
}

asig_status asig_table_scale_init(
    asig_table_scale *self,
    double sample_rate,
    int frames,
    const asig_table *table,
    asig_table *outtable,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!oscillator_table_valid(table) || !oscillator_table_valid(outtable))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->table = table;
    self->outtable = outtable;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_table_scale_init_from_server(
    asig_table_scale *self,
    const asig_server *server,
    const asig_table *table,
    asig_table *outtable,
    const asig_allocator *allocator
)
{
    return asig_table_scale_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        table,
        outtable,
        allocator
    );
}

void asig_table_scale_process(asig_table_scale *self)
{
    if (oscillator_table_valid(self->table) && oscillator_table_valid(self->outtable))
    {
        if (self->base.mul_mode == 2 || self->base.add_mode == 2)
        {
            size_t count = self->table->size < self->outtable->size ? self->table->size : self->outtable->size;
            if (count > (size_t)self->base.bufsize)
            {
                count = self->base.bufsize;
            }

            asig_postprocess_fn kernel = asig_postprocess_select(self->base.mul_mode, self->base.add_mode);
            for (size_t i = 0; i < count; i++)
            {
                asig_sample value = self->table->data[i];
                asig_param mul = {
                    (asig_sample)self->base.mul,
                    self->base.mul_stream ? self->base.mul_stream->data + i : NULL
                };
                asig_param add = {
                    (asig_sample)self->base.add,
                    self->base.add_stream ? self->base.add_stream->data + i : NULL
                };
                kernel(&value, 1, mul, add);
                self->outtable->data[i] = value;
            }
        }
        else
        {
            select_mode(self);
            self->process(self);
        }
    }
    else
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
    }
}

void asig_table_scale_destroy(asig_table_scale *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_table_scale_set_table(asig_table_scale *self, const asig_table *table)
{
    if (!self || !self->base.data || !oscillator_table_valid(table))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->table = table;

    return ASIG_OK;
}

asig_status asig_table_scale_set_outtable(asig_table_scale *self, asig_table *outtable)
{
    if (!self || !self->base.data || !oscillator_table_valid(outtable))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->outtable = outtable;

    return ASIG_OK;
}
