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

#include "expseg.h"

#include <limits.h>
#include <math.h>
#include <string.h>

static int points_are_valid(const double *times, const double *targets, int count)
{
    return times && targets && count > 0 && (size_t)count <= SIZE_MAX / sizeof(double) && times[0] <= 0;
}

static void expseg_callback(void *object)
{
    asig_expseg_process(object);
}

static void expseg_expire(void *object)
{
    asig_expseg_stop(object);
}

asig_status asig_expseg_init(
    asig_expseg *self,
    double sample_rate,
    int frames,
    const double *times,
    const double *targets,
    int count,
    int loop,
    int init_to_first_value,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!points_are_valid(times, targets, count) || !asig_sample_rate_is_valid(sample_rate) ||
        !isfinite(1.0 / sample_rate))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, expseg_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->times = selected.alloc(selected.context, count * sizeof(double));
    self->targets = selected.alloc(selected.context, count * sizeof(double));
    if (!self->times || !self->targets)
    {
        asig_expseg_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memcpy(self->times, times, count * sizeof(double));
    memcpy(self->targets, targets, count * sizeof(double));
    self->point_count = count;
    self->new_list = 1;
    self->loop = loop;
    self->sample_to_sec = 1.0 / sample_rate;
    self->exp = self->exp_tmp = 10;
    self->inverse = self->inverse_tmp = 1;
    self->base.stream.on_duration = expseg_expire;
    if (init_to_first_value)
    {
        for (int i = 0; i < frames; i++)
        {
            self->base.data[i] = targets[0];
        }
    }

    return ASIG_OK;
}

asig_status asig_expseg_init_from_server(
    asig_expseg *self,
    const asig_server *server,
    const double *times,
    const double *targets,
    int count,
    int loop,
    int init_to_first_value,
    const asig_allocator *allocator
)
{
    return asig_expseg_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        times,
        targets,
        count,
        loop,
        init_to_first_value,
        allocator
    );
}

void asig_expseg_destroy(asig_expseg *self)
{
    if (!self)
    {
        return;
    }

    asig_allocator allocator = self->base.allocator;
    asig_object_destroy(&self->base);
    if (self->times)
    {
        allocator.free(allocator.context, self->times);
    }

    if (self->targets)
    {
        allocator.free(allocator.context, self->targets);
    }

    if (self->pending_times)
    {
        allocator.free(allocator.context, self->pending_times);
    }

    if (self->pending_targets)
    {
        allocator.free(allocator.context, self->pending_targets);
    }

    memset(self, 0, sizeof(*self));
}

asig_status asig_expseg_set_points(asig_expseg *self, const double *times, const double *targets, int count)
{
    if (!self || !self->base.data || !points_are_valid(times, targets, count))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator *allocator = &self->base.allocator;
    double *new_times = allocator->alloc(allocator->context, count * sizeof(double));
    if (!new_times)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    double *new_targets = allocator->alloc(allocator->context, count * sizeof(double));
    if (!new_targets)
    {
        allocator->free(allocator->context, new_times);

        return ASIG_OUT_OF_MEMORY;
    }

    memcpy(new_times, times, count * sizeof(double));
    memcpy(new_targets, targets, count * sizeof(double));
    if (self->pending_times)
    {
        allocator->free(allocator->context, self->pending_times);
    }

    if (self->pending_targets)
    {
        allocator->free(allocator->context, self->pending_targets);
    }

    self->pending_times = new_times;
    self->pending_targets = new_targets;
    self->pending_count = count;
    self->new_list = 1;

    return ASIG_OK;
}

void asig_expseg_restart(asig_expseg *self)
{
    if (self->new_list == 1 && self->pending_times)
    {
        double *old_times = self->times;
        double *old_targets = self->targets;
        int old_count = self->point_count;
        self->times = self->pending_times;
        self->targets = self->pending_targets;
        self->point_count = self->pending_count;
        self->pending_times = old_times;
        self->pending_targets = old_targets;
        self->pending_count = old_count;
    }

    self->new_list = 0;
    self->current_time = 0.0;
    self->current_value = self->targets[0];
    self->which = 0;
    self->flag = 1;
    self->exp = self->exp_tmp;
    self->inverse = self->inverse_tmp;
    self->ok_to_pause = 1;
    self->pointer = 0.0;
}

void asig_expseg_play(asig_expseg *self)
{
    asig_expseg_restart(self);
    asig_object_play(&self->base);
}

void asig_expseg_prepare_stop(asig_expseg *self)
{
    self->ok_to_pause = 0;
}

void asig_expseg_stop(asig_expseg *self)
{
    asig_expseg_prepare_stop(self);
    asig_object_stop(&self->base);
}

void asig_expseg_pause(asig_expseg *self)
{
    if (self->ok_to_pause == 1)
    {
        self->flag = 1 - self->flag;
    }
}

void asig_expseg_clear(asig_expseg *self)
{
    self->current_value = 0.0;
    memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
}

asig_status asig_expseg_set_loop(asig_expseg *self, int enabled)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->loop = enabled;

    return ASIG_OK;
}

asig_status asig_expseg_set_exp(asig_expseg *self, double exponent)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->exp_tmp = exponent;

    return ASIG_OK;
}

asig_status asig_expseg_set_inverse(asig_expseg *self, int enabled)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->inverse_tmp = enabled;

    return ASIG_OK;
}

void asig_expseg_process(asig_expseg *self)
{
    int i;
    double scl;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (self->flag == 1)
        {
            if (self->current_time >= self->times[self->which])
            {
                self->which++;

                if (self->which == self->point_count)
                {
                    if (self->loop == 1)
                    {
                        asig_expseg_restart(self);
                    }
                    else
                    {
                        self->flag = 0;
                        self->current_value = self->targets[self->which - 1];
                        self->ok_to_pause = 0;
                        self->pointer = 0.0;
                    }
                    self->base.data[i] = (asig_sample)self->current_value;
                    continue;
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

            if (self->current_time <= self->times[self->point_count - 1])
            {
                if (self->pointer >= 1.0)
                {
                    self->pointer = 1.0;
                }

                if (self->inverse == 1 && self->range < 0.0)
                {
                    scl = 1.0 - pow(1.0 - self->pointer, self->exp);
                }
                else
                {
                    scl = pow(self->pointer, self->exp);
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
    self->base.postprocess(&self->base);
}
