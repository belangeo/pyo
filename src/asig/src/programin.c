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

#include "programin.h"

#include <limits.h>
#include <math.h>
#include <string.h>

static void asig_programin_translate_midi(asig_programin *self, const asig_midi_message *buffer, int count)
{
    int i, ok;

    for (i = 0; i < count; i++)
    {
        int status = asig_midi_status(buffer[i].message);    // Temp note event holders
        int number = asig_midi_data1(buffer[i].message);

        if (self->channel == 0)
        {
            if ((status & 0xF0) == 0xc0)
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
            if (status == (0xc0 | (self->channel - 1)))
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
            self->value = (asig_sample)number;
            break;
        }
    }
}

void asig_programin_process(asig_programin *self)
{
    const asig_midi_message *tmp;
    int i, count;

    tmp = self->midi_input->events;
    count = (int)self->midi_input->count;

    if (count > 0)
    {
        asig_programin_translate_midi((asig_programin *)self, tmp, count);
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = self->value;
    }

    self->base.postprocess(&self->base);
}

asig_status asig_programin_set_channel(asig_programin *self, int value)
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
    asig_programin_process(object);
}

void asig_programin_destroy(asig_programin *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_programin_init(
    asig_programin *self,
    double sample_rate,
    int frames,
    const asig_midi_input *midi_input,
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
        channel > 16)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->midi_input = midi_input;
    self->channel = channel;

    return ASIG_OK;
}

asig_status asig_programin_init_from_server(
    asig_programin *self,
    const asig_server *server,
    const asig_midi_input *midi_input,
    int channel,
    const asig_allocator *allocator
)
{
    return asig_programin_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        midi_input,
        channel,
        allocator
    );
}
