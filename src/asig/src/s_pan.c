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

#include "s_pan.h"

#include <string.h>

asig_status asig_s_pan_init(
    asig_s_pan *self,
    const asig_s_panner *producer,
    size_t channel,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!producer)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    const asig_stream *source = asig_multi_output_get_output(&producer->base, channel);

    return asig_output_init(&self->output, producer->base.sr, producer->base.bufsize, source, &selected);
}

void asig_s_pan_process(asig_s_pan *self)
{
    asig_output_process(&self->output);
}

void asig_s_pan_destroy(asig_s_pan *self)
{
    if (!self)
    {
        return;
    }

    asig_output_destroy(&self->output);
}
