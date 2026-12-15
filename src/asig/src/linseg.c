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

#include "linseg.h"

#include <string.h>

/* Validate owned array dimensions without modifying the supplied snapshot. */
static int points_are_valid(const double *times, const double *targets, int count)
{
    return times && targets && count > 0 && (size_t)count <= SIZE_MAX / sizeof(double) / 2;
}

static void process_callback(void *object)
{
    asig_linseg_process(object);
}

static void duration_callback(void *object)
{
    asig_linseg_stop(object);
}

asig_status asig_linseg_init(
    asig_linseg *self,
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
    if (!points_are_valid(times, targets, count))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->storage = selected.alloc(selected.context, (size_t)count * 2 * sizeof(*self->storage));
    if (!self->storage)
    {
        asig_linseg_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    self->times = self->storage;
    self->targets = self->storage + count;
    memcpy(self->times, times, (size_t)count * sizeof(*times));
    memcpy(self->targets, targets, (size_t)count * sizeof(*targets));
    self->point_count = count;
    self->loop = loop;
    self->new_list = 1;
    self->sample_to_sec = 1.0 / sample_rate;
    self->base.stream.on_duration = duration_callback;
    if (init_to_first_value)
    {
        for (int i = 0; i < frames; ++i)
        {
            self->base.data[i] = targets[0];
        }
    }

    return ASIG_OK;
}

asig_status asig_linseg_init_from_server(
    asig_linseg *self,
    const asig_server *server,
    const double *times,
    const double *targets,
    int count,
    int loop,
    int init_to_first_value,
    const asig_allocator *allocator
)
{
    return asig_linseg_init(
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

asig_status asig_linseg_set_points(asig_linseg *self, const double *times, const double *targets, int count)
{
    if (!self || !self->base.data || !points_are_valid(times, targets, count))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    double *storage = self->base.allocator.alloc(
        self->base.allocator.context,
        (size_t)count * 2 * sizeof(*storage)
    );
    if (!storage)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memcpy(storage, times, (size_t)count * sizeof(*times));
    memcpy(storage + count, targets, (size_t)count * sizeof(*targets));
    if (self->pending_storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->pending_storage);
    }

    self->pending_storage = storage;
    self->pending_times = storage;
    self->pending_targets = storage + count;
    self->pending_count = count;
    self->new_list = 1;

    return ASIG_OK;
}

void asig_linseg_restart(asig_linseg *self)
{
    if (!self || !self->storage)
    {
        return;
    }

    if (self->new_list)
    {
        if (self->pending_count)
        {
            double *previous = self->storage;
            self->storage = self->pending_storage;
            self->times = self->pending_times;
            self->targets = self->pending_targets;
            self->point_count = self->pending_count;
            self->pending_storage = previous;
            self->pending_times = NULL;
            self->pending_targets = NULL;
            self->pending_count = 0;
        }

        self->new_list = 0;
    }

    self->current_time = 0;
    self->current_value = self->targets[0];
    self->which = 0;
    self->flag = 1;
    self->ok_to_pause = 1;
}

void asig_linseg_play(asig_linseg *self)
{
    if (!self || !self->storage)
    {
        return;
    }

    asig_linseg_restart(self);
    asig_object_play(&self->base);
}

void asig_linseg_prepare_stop(asig_linseg *self)
{
    if (self)
    {
        self->ok_to_pause = 0;
    }
}

void asig_linseg_stop(asig_linseg *self)
{
    if (!self || !self->storage)
    {
        return;
    }

    asig_linseg_prepare_stop(self);
    asig_object_stop(&self->base);
}

void asig_linseg_pause(asig_linseg *self)
{
    if (self && self->ok_to_pause == 1)
    {
        self->flag = 1 - self->flag;
    }
}

void asig_linseg_clear(asig_linseg *self)
{
    if (!self || !self->base.data)
    {
        return;
    }

    self->current_value = 0;
    memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(*self->base.data));
}

asig_status asig_linseg_set_loop(asig_linseg *self, int value)
{
    if (!self || !self->storage)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->loop = value;

    return ASIG_OK;
}

void asig_linseg_process(asig_linseg *self)
{
    int i;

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
                        asig_linseg_restart(self);
                    }
                    else
                    {
                        self->flag = 0;
                        self->ok_to_pause = 0;
                        self->current_value = self->targets[self->which - 1];
                    }
                }
                else
                {
                    if ((self->times[self->which] - self->times[self->which - 1]) <= self->sample_to_sec)
                    {
                        self->increment = self->targets[self->which] - self->current_value;
                    }
                    else
                    {
                        double targetDiff = self->targets[self->which] - self->targets[self->which - 1];
                        double timeDiff = self->times[self->which] - self->times[self->which - 1];
                        self->increment = targetDiff / (timeDiff / self->sample_to_sec);
                    }

                    self->current_value = (asig_sample)self->targets[self->which - 1];
                    self->current_time += self->sample_to_sec;
                }

                self->base.data[i] = (asig_sample)self->current_value;
                continue;
            }

            if (self->current_time <= self->times[self->point_count - 1])
            {
                self->current_value += self->increment;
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

void asig_linseg_destroy(asig_linseg *self)
{
    if (!self)
    {
        return;
    }

    asig_allocator allocator = self->base.allocator;
    asig_object_destroy(&self->base);
    if (self->storage)
    {
        allocator.free(allocator.context, self->storage);
    }

    if (self->pending_storage)
    {
        allocator.free(allocator.context, self->pending_storage);
    }

    memset(self, 0, sizeof(*self));
}
