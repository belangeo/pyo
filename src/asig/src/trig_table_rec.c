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

#include "trig_table_rec.h"
#include "table_internal.h"

#include <limits.h>
#include <string.h>

/* Opaque native scheduling owner. */
static void process_callback(void *object)
{
    asig_trig_table_rec_process(object);
}

asig_status asig_trig_table_rec_init(
    asig_trig_table_rec *self,
    double sample_rate,
    int frames,
    asig_table *table,
    const asig_stream *input,
    const asig_stream *trigger,
    asig_sample fade_time,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (frames <= 0 || (size_t)frames > SIZE_MAX / (3 * sizeof(asig_sample)) ||
        !table || !table->data || !asig_table_size_is_valid(table->size) ||
        !asig_stream_is_valid(
            input,
            frames
        ) || !asig_stream_is_valid(trigger, frames) || !isfinite(fade_time) || fade_time < 0)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input = input;
    self->table = table;
    self->trigger = trigger;
    self->triggers = self->base.allocator.alloc(self->base.allocator.context, (size_t)frames * 3 * sizeof(asig_sample));
    if (!self->triggers)
    {
        asig_trig_table_rec_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->triggers, 0, (size_t)frames * 3 * sizeof(asig_sample));
    self->active = 0;
    self->time = self->triggers + frames;
    self->scratch = self->time + frames;
    self->fade_time = fade_time;
    if (fade_time * sample_rate >= table->size * .5)
    {
        self->fade_time = table->size * .499 / sample_rate;
    }

    /* Preserve the triggered recorder's nearest-sample rounding and half-sample offset. */
#ifdef ASIG_USE_DOUBLE
    self->fade_samples = self->fade_time == 0 ? 0 : round(self->fade_time * sample_rate + .5);
#else
    self->fade_samples = self->fade_time == 0 ? 0 : roundf(self->fade_time * sample_rate + .5);
#endif // ASIG_USE_DOUBLE

    return ASIG_OK;
}

void asig_trig_table_rec_destroy(asig_trig_table_rec *self)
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

asig_status asig_trig_table_rec_set_table(asig_trig_table_rec *self, asig_table *table)
{
    if (!self || !(table && table->data && asig_table_size_is_valid(table->size)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->table = table;

    return ASIG_OK;
}

asig_status asig_trig_table_rec_set_input(asig_trig_table_rec *self, const asig_stream *input)
{
    if (!self || !(asig_stream_is_valid(input, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

void asig_trig_table_rec_reset(asig_trig_table_rec *self)
{
    self->pointer = 0;
    self->active = 0;
}

void asig_trig_table_rec_process(asig_trig_table_rec *self)
{
    int i, j, num;
    asig_sample val;
    ptrdiff_t upBound;
    ptrdiff_t size = (ptrdiff_t)self->table->size;

    const asig_sample *in = self->input->data;
    const asig_sample *trig = self->trigger->data;

    if (self->pointer > size)
    {
        self->pointer = size;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->triggers[i] = 0.0;
    }

    if (self->active == 1)
    {
        if ((size - self->pointer) >= self->base.bufsize)
        {
            num = self->base.bufsize;
        }
        else
        {
            num = size - self->pointer;

            if (self->active == 1)
            {
                if (num <= 0)
                {
                    self->triggers[0] = 1.0;
                }
                else
                {
                    self->triggers[num - 1] = 1.0;
                }

                self->active = 0;
            }
        }

        if (self->pointer < size)
        {
            upBound = size - self->fade_samples;

            asig_sample *buffer = self->scratch;
            memset(buffer, 0, (size_t)num * sizeof(*buffer));

            for (i = 0; i < num; i++)
            {
                if (self->pointer < self->fade_samples)
                {
                    val = self->pointer / self->fade_samples;
                }
                else if (self->pointer > upBound)
                {
                    val = (size - self->pointer) / self->fade_samples;
                }
                else
                {
                    val = 1.;
                }

                buffer[i] = in[i] * val;
                self->time[i] = self->pointer++;
            }

            asig_table_record_chunk(self->table, buffer, num);

            if (num < self->base.bufsize)
            {
                for (i = num; i < self->base.bufsize; i++)
                {
                    self->time[i] = self->pointer;
                }
            }
        }
    }
    else
    {
        for (j = 0; j < self->base.bufsize; j++)
        {
            self->time[j] = self->pointer;

            if (trig[j] == 1.0)
            {
                self->active = 1;
                self->pointer = 0;
                self->table->pointer = 0;

                if (size >= self->base.bufsize)
                {
                    num = self->base.bufsize - j;
                }
                else
                {
                    num = size < (self->base.bufsize - j) ? size : (self->base.bufsize - j);

                    if (self->active == 1)
                    {
                        if (num <= 0)
                        {
                            self->triggers[0] = 1.0;
                        }
                        else
                        {
                            self->triggers[num - 1] = 1.0;
                        }

                        self->active = 0;
                    }
                }

                upBound = size - self->fade_samples;

                asig_sample *buffer = self->scratch;
                memset(buffer, 0, (size_t)num * sizeof(*buffer));

                for (i = 0; i < num; i++)
                {
                    if (self->pointer < self->fade_samples)
                    {
                        val = self->pointer / self->fade_samples;
                    }
                    else if (self->pointer > upBound)
                    {
                        val = (size - self->pointer) / self->fade_samples;
                    }
                    else
                    {
                        val = 1.;
                    }

                    buffer[i] = in[i + j] * val;
                    self->time[i + j] = self->pointer++;
                }

                asig_table_record_chunk(self->table, buffer, num);

                if (num < (self->base.bufsize - j))
                {
                    for (i = num; i < (self->base.bufsize - j); i++)
                    {
                        self->time[i + j] = self->pointer;
                    }
                }

                break;
            }
        }
    }
}
