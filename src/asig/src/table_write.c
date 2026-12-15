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

#include "table_write.h"

#include <math.h>
#include <string.h>

static void table_write_callback(void *object)
{
    asig_table_write_process(object);
}

asig_status asig_table_write_init(
    asig_table_write *self,
    double sample_rate,
    int frames,
    asig_table *table,
    const asig_stream *input,
    const asig_stream *pos,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    memset(self, 0, sizeof(*self));
    if (!table || !table->data || !asig_table_size_is_valid(table->size) ||
        !asig_stream_is_valid(input, frames) || !asig_stream_is_valid(pos, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, allocator, table_write_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->table = table;
    self->input = input;
    self->pos = pos;
    self->max_window = 1024;
    self->last_pos = -1;

    return ASIG_OK;
}

asig_status asig_table_write_init_from_server(
    asig_table_write *self,
    const asig_server *server,
    asig_table *table,
    const asig_stream *input,
    const asig_stream *pos,
    const asig_allocator *allocator
)
{
    return asig_table_write_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        table,
        input,
        pos,
        allocator
    );
}

void asig_table_write_destroy(asig_table_write *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_table_write_process(asig_table_write *self)
{
    int i;
    ptrdiff_t j, ipos;

    asig_sample feed = self->table->feedback;
    asig_sample *tablelist = self->table->data;
    ptrdiff_t size = (ptrdiff_t)self->table->size;

    const asig_sample *in = self->input->data;
    const asig_sample *pos = self->pos->data;

    /* A resized descriptor can invalidate history without changing the connection. */
    if (self->last_pos >= size)
    {
        self->last_pos = -1;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        /* Check in floating point before converting an untrusted position to an index. */
        asig_sample rounded = self->mode == 0 ? pos[i] * size : pos[i];
        double position = (double)rounded + 0.5;
        if (!isfinite(position) || position <= -1 || position >= (double)size)
        {
            continue;
        }

        ipos = (ptrdiff_t)position;

        if (ipos >= 0 && ipos < size)
        {
            if (self->last_pos < 0)   /* Init case. */
            {
                self->value_in_table = tablelist[ipos];
                self->count = 1;
                self->accum = in[i];
                tablelist[ipos] = in[i] + tablelist[ipos] * feed;
            }
            else if (ipos == self->last_pos)   /* Same position, average inputs. */
            {
                self->count += 1;
                self->accum += in[i];
                tablelist[ipos] = self->accum / self->count + self->value_in_table * feed;
            }
            else   /* Position changed. */
            {
                ptrdiff_t steps, dir;

                if (ipos > self->last_pos)   /* Move forward. */
                {
                    steps = ipos - self->last_pos;

                    if (steps > self->max_window)
                    {
                        steps = 1;
                    }

                    dir = 1;
                }
                else   /* Move backward. */
                {
                    steps = self->last_pos - ipos;

                    if (steps > self->max_window)
                    {
                        steps = 1;
                    }

                    dir = -1;
                }

                self->value_in_table = tablelist[ipos];
                self->count = 1;
                self->accum = in[i];

                if (steps < 2)   /* Moved one sample, no need to interpolate. */
                {
                    tablelist[ipos] = in[i] + tablelist[ipos] * feed;
                }
                else   /* Interpolate between last pos and current pos. */
                {
                    asig_sample inc = (in[i] - self->last_value) / steps;

                    for (j = 1; j <= steps; j++)
                    {
                        asig_sample val = self->last_value + inc * j;
                        tablelist[self->last_pos + j * dir] = val + tablelist[self->last_pos + j * dir] * feed;
                    }
                }
            }

            self->last_pos = ipos;
            self->last_value = in[i];
        }
    }
}

void asig_table_write_play(asig_table_write *self)
{
    asig_object_play(&self->base);
}

void asig_table_write_stop(asig_table_write *self)
{
    asig_object_stop(&self->base);
}

asig_status asig_table_write_set_table(asig_table_write *self, asig_table *table)
{
    if (!self || !table || !table->data || !asig_table_size_is_valid(table->size))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->table = table;
    if (self->last_pos >= 0 && (size_t)self->last_pos >= table->size)
    {
        self->last_pos = -1;
    }

    return ASIG_OK;
}

asig_status asig_table_write_set_input(asig_table_write *self, const asig_stream *source)
{
    if (!self || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = source;
    return ASIG_OK;
}

asig_status asig_table_write_set_pos(asig_table_write *self, const asig_stream *source)
{
    if (!self || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->pos = source;
    return ASIG_OK;
}

void asig_table_write_set_mode(asig_table_write *self, int mode)
{
    self->mode = mode;
}

void asig_table_write_set_max_window(asig_table_write *self, int max_window)
{
    self->max_window = max_window;
}
