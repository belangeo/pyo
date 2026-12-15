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

#include "raw_midi.h"

#include <limits.h>
#include <math.h>
#include <string.h>

void asig_raw_midi_process(asig_raw_midi *self)
{
    const asig_midi_message *events = self->midi_input->events;
    size_t count = self->midi_input->count;
    for (size_t i = 0; i < count; i++)
    {
        int status = asig_midi_status(events[i].message);
        int first = asig_midi_data1(events[i].message);
        int second = asig_midi_data2(events[i].message);
        if (self->callback)
        {
            self->callback(self->object, status, first, second);
        }
    }
}

static void process_callback(void *object)
{
    asig_raw_midi_process(object);
}

void asig_raw_midi_destroy(asig_raw_midi *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_raw_midi_init(
    asig_raw_midi *self,
    double sample_rate,
    int frames,
    const asig_midi_input *midi_input,
    asig_midi_raw_fn callback,
    void *object,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_midi_input_is_valid(midi_input))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->midi_input = midi_input;
    self->callback = callback;
    self->object = object;

    return ASIG_OK;
}

asig_status asig_raw_midi_init_from_server(
    asig_raw_midi *self,
    const asig_server *server,
    const asig_midi_input *midi_input,
    asig_midi_raw_fn callback,
    void *object,
    const asig_allocator *allocator
)
{
    return asig_raw_midi_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        midi_input,
        callback,
        object,
        allocator
    );
}
