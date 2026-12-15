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

#include "stream.h"

#include <string.h>

int asig_stream_is_valid(const asig_stream *self, int frames)
{
    return self && self->data && frames >= 0 && self->bufsize >= frames;
}

void asig_stream_init(asig_stream *s, int frames, asig_sample *data, void (*process)(void *object), void *object)
{
    memset(s, 0, sizeof(*s));
    s->bufsize = frames;
    s->data = data;
    s->process = process;
    s->object = object;
}

void asig_stream_start(asig_stream *s, int wait_blocks, int duration_blocks, int channel, int to_output)
{
    s->chnl = channel;
    s->todac = to_output;
    s->duration = duration_blocks;
    s->buffer_count_wait = wait_blocks > 0 ? wait_blocks : 0;
    s->active = wait_blocks <= 0;
    if (!s->active && s->data && s->bufsize > 0)
        memset(s->data, 0, (size_t)s->bufsize * sizeof(*s->data));
}

void asig_stream_stop(asig_stream *s)
{
    s->active = s->chnl = s->todac = 0;
    if (s->data && s->bufsize > 0)
        memset(s->data, 0, (size_t)s->bufsize * sizeof(*s->data));
}

void asig_stream_increment_wait(asig_stream *s)
{
    if (++s->buffer_count >= s->buffer_count_wait)
    {
        s->active = 1;
        s->buffer_count_wait = s->buffer_count = 0;
    }
}

int asig_stream_increment_duration(asig_stream *s)
{
    if (++s->buffer_count < s->duration)
        return 0;
    if (s->on_duration)
        s->on_duration(s->object);
    else
        asig_stream_stop(s);
    s->duration = s->buffer_count = 0;
    return 1;
}
