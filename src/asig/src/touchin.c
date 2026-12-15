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

#include "touchin.h"

#include <limits.h>
#include <math.h>
#include <string.h>

static int asig_touchin_translate_midi(asig_touchin *self, const asig_midi_message *buffer, int j)
{
    int ok, posto = -1;
    int status = asig_midi_status(buffer[j].message);    // Temp note event holders
    int number = asig_midi_data1(buffer[j].message);

    if (self->channel == 0)
    {
        if ((status & 0xF0) == 0xd0)
        {
            ok = 1;
        }

        else
        {
            ok = 0;
        }

    }
    else
    {
        if (status == (0xd0 | (self->channel - 1)))
        {
            ok = 1;
        }

        else
        {
            ok = 0;
        }

    }

    if (ok == 1)
    {
        self->value = (number / 127.) * (self->max_scale - self->min_scale) + self->min_scale;
        posto = asig_midi_input_position(self->midi_input, buffer[j].timestamp, self->base.sr, self->base.bufsize);
    }

    return posto;
}

void asig_touchin_process(asig_touchin *self)
{
    const asig_midi_message *tmp;
    int i, j, count, posto, oldpos = 0;
    asig_sample oldval = 0.0;

    tmp = self->midi_input->events;
    count = (int)self->midi_input->count;

    if (count == 0)
    {
        for (i = 0; i < self->base.bufsize; i++)
        {
            self->base.data[i] = self->value;
        }
    }
    else
    {
        for (j = 0; j < count; j++)
        {
            oldval = self->value;
            posto = asig_touchin_translate_midi((asig_touchin *)self, tmp, j);

            if (posto == -1)
            {
                continue;
            }

            for (i = oldpos; i < posto; i++)
            {
                self->base.data[i] = oldval;
            }

            oldpos = posto;
        }

        for (i = oldpos; i < self->base.bufsize; i++)
        {
            self->base.data[i] = self->value;
        }
    }

    self->base.postprocess(&self->base);
}

asig_status asig_touchin_set_min_scale(asig_touchin *self, asig_sample value)
{
    if (!self || !self->base.data || !(isfinite(value)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->min_scale = value;

    return ASIG_OK;
}

asig_status asig_touchin_set_max_scale(asig_touchin *self, asig_sample value)
{
    if (!self || !self->base.data || !(isfinite(value)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->max_scale = value;

    return ASIG_OK;
}

asig_status asig_touchin_set_channel(asig_touchin *self, int value)
{
    if (!self || !self->base.data || !(value >= 0 && value <= 16))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->channel = value;

    return ASIG_OK;
}

static void process_callback(void *object)
{
    asig_touchin_process(object);
}

void asig_touchin_destroy(asig_touchin *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_touchin_init(
    asig_touchin *self,
    double sample_rate,
    int frames,
    const asig_midi_input *midi_input,
    asig_sample min_scale,
    asig_sample max_scale,
    asig_sample value,
    int channel,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_midi_input_is_valid(midi_input) ||
        channel < 0 ||
        channel > 16 ||
        !isfinite(min_scale) ||
        !isfinite(max_scale) ||
        !isfinite(value))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->midi_input = midi_input;
    self->min_scale = min_scale;
    self->max_scale = max_scale;
    self->value = value;
    self->channel = channel;

    return ASIG_OK;
}

asig_status asig_touchin_init_from_server(
    asig_touchin *self,
    const asig_server *server,
    const asig_midi_input *midi_input,
    asig_sample min_scale,
    asig_sample max_scale,
    asig_sample value,
    int channel,
    const asig_allocator *allocator
)
{
    return asig_touchin_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        midi_input,
        min_scale,
        max_scale,
        value,
        channel,
        allocator
    );
}
