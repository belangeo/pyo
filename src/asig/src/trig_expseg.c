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

#include "trig_expseg.h"
#include "trig_internal.h"

/* Activate prepared point storage without allocating in the render callback. */
static void reinit(asig_trig_expseg *self)
{
    if (self->new_list)
    {
        asig_sample *retired = self->times;
        int retired_count = self->list_size;
        self->times = self->pending_points;
        self->list_size = self->pending_count;
        self->targets = self->times + self->list_size;
        self->pending_points = retired;
        self->pending_count = retired_count;
        self->new_list = 0;
    }

    self->current_time = 0.0;
    self->current_value = self->targets[0];
    self->which = 0;
    self->flag = 1;
    self->exp = self->exp_tmp;
    self->inverse = self->inverse_tmp;
}

static void kernel_generate(asig_trig_expseg *self)
{
    int i;
    asig_sample scl;
    const asig_sample *in = self->input_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->trigs_buffer[i] = 0.0;

        if (in[i] == 1)
        {
            reinit(self);
        }

        if (self->flag == 1)
        {
            if (self->current_time >= self->times[self->which])
            {
                self->which++;

                if (self->which == self->list_size)
                {
                    self->trigs_buffer[i] = 1.0;
                    self->flag = 0;
                    self->current_value = self->targets[self->which - 1];
                }
                else
                {
                    self->range = self->targets[self->which] - self->targets[self->which - 1];
                    self->steps = (self->times[self->which] - self->times[self->which - 1]) * self->base.sr;

                    if (self->steps <= 0)
                    {
                        self->inc = 1.0;
                    }
                    else
                    {
                        self->inc = 1.0 / self->steps;
                    }

                    self->pointer = 0.0;
                }
            }

            if (self->flag && self->current_time <= self->times[self->list_size - 1])
            {
                if (self->pointer >= 1.0)
                {
                    self->pointer = 1.0;
                }

                if (self->inverse == 1 && self->range < 0.0)
                {
                    scl = 1.0 - RANDOM_POW(1.0 - self->pointer, self->exp);
                }
                else
                {
                    scl = RANDOM_POW(self->pointer, self->exp);
                }

                self->current_value = scl * self->range + self->targets[self->which - 1];
                self->pointer += self->inc;
            }

            self->base.data[i] = (asig_sample)self->current_value;
            self->current_time += self->sample_to_sec;
        }
        else
        {
            self->base.data[i] = (asig_sample)self->current_value;
        }
    }
}

/* Cache scalar/audio mode selection independently of output arithmetic. */
static void select_process(asig_trig_expseg *self)
{
    self->process = kernel_generate;
}

/* Native stream callbacks carry the concrete object as an opaque owner. */
static void process_callback(void *object)
{
    asig_trig_expseg_process(object);
}

asig_status asig_trig_expseg_init(
    asig_trig_expseg *self,
    double sample_rate,
    int frames,
    const asig_allocator *allocator
)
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

    self->exp = self->exp_tmp = 10;
    self->inverse = self->inverse_tmp = 1;
    self->sample_to_sec = 1. / self->base.sr;
    self->trigs_buffer = self->base.allocator.alloc(self->base.allocator.context, (size_t)frames * sizeof(asig_sample));
    if (!self->trigs_buffer)
    {
        asig_trig_expseg_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->trigs_buffer, 0, (size_t)frames * sizeof(asig_sample));
    asig_stream_init(&self->completion, frames, self->trigs_buffer, NULL, NULL);
    select_process(self);

    return ASIG_OK;
}

asig_status asig_trig_expseg_init_from_server(
    asig_trig_expseg *self,
    const asig_server *server,
    const asig_allocator *allocator
)
{
    return asig_trig_expseg_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_trig_expseg_process(asig_trig_expseg *self)
{
    if (!self->input_stream || (!self->list_size && !self->new_list))
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
        return;
    }

    self->process(self);
    self->base.postprocess(&self->base);
}

void asig_trig_expseg_destroy(asig_trig_expseg *self)
{
    if (!self)
    {
        return;
    }

    if (self->trigs_buffer)
    {
        self->base.allocator.free(self->base.allocator.context, self->trigs_buffer);
    }

    if (self->times)
    {
        self->base.allocator.free(self->base.allocator.context, self->times);
    }

    if (self->pending_points)
    {
        self->base.allocator.free(self->base.allocator.context, self->pending_points);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_trig_expseg_set_input(asig_trig_expseg *self, double value, const asig_stream *source)
{
    (void)value;
    if (!self || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_trig_expseg_set_points(
    asig_trig_expseg *self,
    const asig_sample *times,
    const asig_sample *targets,
    size_t count
)
{
    if (!self ||
        !times ||
        !targets ||
        count < 2 ||
        count > INT_MAX ||
        count > SIZE_MAX / (2 * sizeof(*times)) ||
        times[0] != 0)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (size_t i = 0; i < count; i++)
    {
        if (!isfinite(times[i]) || !isfinite(targets[i]) || (i && times[i] < times[i - 1]))
        {
            return ASIG_INVALID_ARGUMENT;
        }
    }

    asig_sample *copy = self->base.allocator.alloc(self->base.allocator.context, count * 2 * sizeof(*copy));
    if (!copy)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memcpy(copy, times, count * sizeof(*copy));
    memcpy(copy + count, targets, count * sizeof(*copy));
    self->base.allocator.free(self->base.allocator.context, self->pending_points);
    self->pending_points = copy;
    self->pending_count = (int)count;
    self->new_list = 1;

    return ASIG_OK;
}

asig_status asig_trig_expseg_set_shape(asig_trig_expseg *self, double exponent, int inverse)
{
    if (!self || !isfinite(exponent) || (inverse != 0 && inverse != 1))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->exp_tmp = exponent;
    self->inverse_tmp = inverse;

    return ASIG_OK;
}
