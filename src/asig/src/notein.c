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

#include "notein.h"

#include <limits.h>
#include <math.h>
#include <string.h>

void asig_notein_process(asig_notein *self)
{
    int i, posto;
    asig_sample tmp = asig_midi_note_get_value(self->handler, self->voice, self->mode, &posto);

    if (self->last_value == tmp)
    {
        if (self->mode == 0 && tmp != -1)
        {
            for (i = 0; i < self->base.bufsize; i++)
            {
                self->base.data[i] = tmp;
            }
        }
        else if (self->mode == 1)
        {
            for (i = 0; i < self->base.bufsize; i++)
            {
                self->base.data[i] = tmp;
            }

            self->base.postprocess(&self->base);
        }
    }
    else   /* There is a new note to compute. */
    {
        if (self->mode == 0 && tmp != -1)
        {
            for (i = 0; i < self->base.bufsize; i++)
            {
                if (i < posto)
                {
                    self->base.data[i] = self->last_pitch;
                }

                else
                {
                    self->base.data[i] = tmp;
                }

            }
        }
        else if (self->mode == 1)
        {
            for (i = 0; i < self->base.bufsize; i++)
            {
                if (i < posto)
                {
                    self->base.data[i] = self->last_value;
                }

                else
                {
                    self->base.data[i] = tmp;
                }

            }

            self->base.postprocess(&self->base);
        }

        self->last_value = tmp;

        if (tmp != -1)
        {
            self->last_pitch = tmp;
        }

    }
}

static void process_callback(void *object)
{
    asig_notein_process(object);
}

void asig_notein_destroy(asig_notein *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_notein_init(
    asig_notein *self,
    double sample_rate,
    int frames,
    const asig_midi_note *handler,
    int voice,
    int mode,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!handler ||
        !handler->base.samples ||
        sample_rate != handler->base.sr || frames != handler->base.bufsize ||
        voice < 0 ||
        voice >= handler->voices ||
        mode < 0 ||
        mode > 1)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->handler = handler;
    self->voice = voice;
    self->mode = mode;
    self->last_value = -1;

    return ASIG_OK;
}

asig_status asig_notein_init_from_server(
    asig_notein *self,
    const asig_server *server,
    const asig_midi_note *handler,
    int voice,
    int mode,
    const asig_allocator *allocator
)
{
    return asig_notein_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        handler,
        voice,
        mode,
        allocator
    );
}
