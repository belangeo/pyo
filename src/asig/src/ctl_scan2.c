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

#include "ctl_scan2.h"

#include <limits.h>
#include <math.h>
#include <string.h>

void asig_ctl_scan2_process(asig_ctl_scan2 *self)
{
    const asig_midi_message *events = self->midi_input->events;
    size_t count = self->midi_input->count;
    for (size_t i = 0; i < count; i++)
    {
        int status = asig_midi_status(events[i].message);
        int first = asig_midi_data1(events[i].message);
        int second = asig_midi_data2(events[i].message);
        if ((status & 0xF0) == 0xB0)
        {
            int channel = status - 0xB0 + 1;
            if (first != self->ctl_number || channel != self->midi_channel)
            {
                self->ctl_number = first;
                self->midi_channel = channel;
                if (self->on_change)
                {
                    self->on_change(self->object, first, second, channel);
                }
            }

            if (self->print_enabled == 1 && self->on_print)
            {
                self->on_print(self->object, self->ctl_number, second, channel);
            }
        }
    }
}

void asig_ctl_scan2_reset(asig_ctl_scan2 *self)
{
    self->ctl_number = -1;
    self->midi_channel = -1;
}

void asig_ctl_scan2_set_toprint(asig_ctl_scan2 *self, int value)
{
    self->print_enabled = value;
}

static void process_callback(void *object)
{
    asig_ctl_scan2_process(object);
}

void asig_ctl_scan2_destroy(asig_ctl_scan2 *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_ctl_scan2_init(
    asig_ctl_scan2 *self,
    double sample_rate,
    int frames,
    const asig_midi_input *midi_input,
    asig_midi_ctl_fn on_change,
    asig_midi_ctl_fn on_print,
    void *object,
    int print_enabled,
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
    self->on_change = on_change;
    self->on_print = on_print;
    self->object = object;
    self->print_enabled = print_enabled;
    self->ctl_number = -1;
    self->midi_channel = -1;

    return ASIG_OK;
}

asig_status asig_ctl_scan2_init_from_server(
    asig_ctl_scan2 *self,
    const asig_server *server,
    const asig_midi_input *midi_input,
    asig_midi_ctl_fn on_change,
    asig_midi_ctl_fn on_print,
    void *object,
    int print_enabled,
    const asig_allocator *allocator
)
{
    return asig_ctl_scan2_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        midi_input,
        on_change,
        on_print,
        object,
        print_enabled,
        allocator
    );
}
