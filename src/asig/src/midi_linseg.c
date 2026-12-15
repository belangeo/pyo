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

#include "midi_linseg.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Adopt prepared storage on a note-on without allocating or freeing in rendering. */
static void adopt_points(asig_midi_linseg *self)
{
    asig_sample *previous = self->storage;
    self->storage = self->pending_storage;
    self->pending_storage = previous;
    self->times = self->storage;
    self->targets = self->storage + self->pending_count;
    self->point_count = self->pending_count;
    self->new_list = 0;
}

static void asig_midi_linseg_reinit(asig_midi_linseg *self)
{
    if (self->new_list == 1)
    {
        adopt_points(self);
        self->new_list = 0;
    }

    if (self->pending_hold != self->hold)
    {
        self->hold = self->pending_hold;
    }

    if (self->hold < 1 || self->hold >= self->point_count)
    {
        self->hold = self->point_count / 2;
    }

    self->current_time = 0.0;

    if (self->current_value == 0.0)
    {
        self->current_value = self->targets[0];
        self->start_from_last = 0;
    }
    else
    {
        self->start_from_last = 1;
    }

    self->which = 0;
    self->flag = 1;
    self->note_on = 1;
    self->waiting = 0;
}

static void generate(asig_midi_linseg *self)
{
    int i;
    asig_sample timefactor = 1.0;
    const asig_sample *in = self->input_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->trigs_buffer[i] = 0.0;

        if (in[i] > 0.0 && self->note_on == 0)
        {
            asig_midi_linseg_reinit((asig_midi_linseg *)self);
            self->amp_scaling = in[i];
        }
        else if (in[i] == 0.0 && self->note_on == 1)
        {
            self->note_on = 0;
            self->waiting = 0;
        }

        if (self->flag == 1)
        {
            if (self->current_time >= self->times[self->which])
            {
                self->which++;

                if (self->which == self->point_count)
                {
                    self->trigs_buffer[i] = 1.0;
                    self->flag = 0;
                    self->current_value = self->targets[self->which - 1] * self->amp_scaling;
                }
                else
                {
                    if ((self->which - 1) == self->hold && self->note_on)
                    {
                        self->current_value = self->targets[self->which - 1] * self->amp_scaling;
                        self->waiting = 1;
                    }

                    if ((self->times[self->which] - self->times[self->which - 1]) <= 0)
                    {
                        self->increment = self->targets[self->which] * self->amp_scaling - self->current_value;
                    }
                    else
                    {
                        timefactor = (self->times[self->which] - self->times[self->which - 1]) / self->sample_to_sec;

                        if (self->start_from_last)
                        {
                            self->increment = (self->targets[self->which] * self->amp_scaling - self->current_value) / timefactor;
                            self->start_from_last = 0;
                        }
                        else
                        {
                            self->increment = (self->targets[self->which] - self->targets[self->which - 1]) * self->amp_scaling / timefactor;
                        }
                    }
                }
            }

            if (self->flag && self->waiting == 0 && self->current_time <= self->times[self->point_count - 1])
            {
                self->current_value += self->increment;
            }

            self->base.data[i] = (asig_sample)self->current_value;

            if (self->waiting == 0)
            {
                self->current_time += self->sample_to_sec;
            }
        }
        else
        {
            self->base.data[i] = (asig_sample)self->current_value;
        }

    }
}

void asig_midi_linseg_process(asig_midi_linseg *self)
{
    generate(self);
    self->base.postprocess(&self->base);
}

asig_status asig_midi_linseg_set_points(
    asig_midi_linseg *self,
    const asig_sample *times,
    const asig_sample *targets,
    int count
)
{
    if (!self || !self->base.data || !times || !targets || count < 1 || (size_t)count > SIZE_MAX / (2 * sizeof(asig_sample)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (int i = 0; i < count; i++)
    {
        if (!isfinite(times[i]) || !isfinite(targets[i]))
        {
            return ASIG_INVALID_ARGUMENT;
        }
    }

    asig_sample *storage = self->base.allocator.alloc(self->base.allocator.context, (size_t)count * 2 * sizeof(asig_sample));
    if (!storage)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memcpy(storage, times, (size_t)count * sizeof(asig_sample));
    memcpy(storage + count, targets, (size_t)count * sizeof(asig_sample));
    if (self->pending_storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->pending_storage);
    }

    self->pending_storage = storage;
    self->pending_count = count;
    self->new_list = 1;

    return ASIG_OK;
}

asig_status asig_midi_linseg_set_hold(asig_midi_linseg *self, int value)
{
    if (!self || !self->base.data || !(1))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->pending_hold = value;

    return ASIG_OK;
}

asig_status asig_midi_linseg_set_input(asig_midi_linseg *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input_stream = input;

    return ASIG_OK;
}

static void process_callback(void *object)
{
    asig_midi_linseg_process(object);
}

void asig_midi_linseg_destroy(asig_midi_linseg *self)
{
    if (!self)
    {
        return;
    }

    if (self->storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->storage);
    }

    if (self->pending_storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->pending_storage);
    }

    if (self->trigs_buffer)
    {
        self->base.allocator.free(self->base.allocator.context, self->trigs_buffer);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_midi_linseg_init(
    asig_midi_linseg *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_sample *times,
    const asig_sample *targets,
    int count,
    int hold,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_stream_is_valid(input, frames) ||
        !times ||
        !targets ||
        count < 1 ||
        (size_t)count > SIZE_MAX / (2 * sizeof(asig_sample)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input_stream = input;
    self->hold = hold;
    self->sample_to_sec = 1. / sample_rate;
    self->amp_scaling = 1;
    self->pending_hold = hold;
    status = asig_midi_linseg_set_points(self, times, targets, count);
    if (status != ASIG_OK)
    {
        asig_midi_linseg_destroy(self);

        return status;
    }

    adopt_points(self);
    self->trigs_buffer = selected.alloc(selected.context, (size_t)frames * sizeof(asig_sample));
    if (!self->trigs_buffer)
    {
        asig_midi_linseg_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->trigs_buffer, 0, (size_t)frames * sizeof(asig_sample));
    asig_stream_init(&self->trigger_stream, frames, self->trigs_buffer, NULL, NULL);

    return ASIG_OK;
}

asig_status asig_midi_linseg_init_from_server(
    asig_midi_linseg *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_sample *times,
    const asig_sample *targets,
    int count,
    int hold,
    const asig_allocator *allocator
)
{
    return asig_midi_linseg_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        times,
        targets,
        count,
        hold,
        allocator
    );
}
