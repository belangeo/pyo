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

#include "input_buffer.h"

#include <string.h>

int asig_input_buffer_size_is_valid(int frames, int channels)
{
    return frames >= 0 && channels >= 0 &&
        (frames == 0 || (size_t)channels <= SIZE_MAX / sizeof(asig_sample) / (size_t)frames);
}

asig_status asig_input_buffer_set(asig_input_buffer *self, const asig_sample *data, int frames, int channels)
{
    if (!self || !asig_input_buffer_size_is_valid(frames, channels))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->data = data;
    self->frames = frames;
    self->channels = channels;

    return ASIG_OK;
}

void asig_input_buffer_clear(asig_input_buffer *self)
{
    if (self)
    {
        memset(self, 0, sizeof(*self));
    }
}
