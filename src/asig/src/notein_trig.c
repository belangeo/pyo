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

#include "notein_trig.h"

#include <limits.h>
#include <math.h>
#include <string.h>

void asig_notein_trig_process(asig_notein_trig *self)
{
    asig_output_process(&self->output);
}

void asig_notein_trig_destroy(asig_notein_trig *self)
{
    if (!self)
    {
        return;
    }

    asig_output_destroy(&self->output);
    memset(self, 0, sizeof(*self));
}

asig_status asig_notein_trig_init(
    asig_notein_trig *self,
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
        voice < 0 ||
        voice >= handler->voices ||
        mode < 0 ||
        mode > 1)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    return asig_output_init(&self->output, handler->base.sr, handler->base.bufsize, asig_midi_note_get_trigger(
        handler,
        voice,
        mode
    ), &selected);
}
