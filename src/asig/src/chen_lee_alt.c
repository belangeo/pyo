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

#include "chen_lee_alt.h"
#include "oscillator_internal.h"

asig_status asig_chen_lee_alt_init(
    asig_chen_lee_alt *self,
    double sample_rate,
    int frames,
    const asig_chen_lee *producer,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!producer || !producer->base.data || producer->base.sr != sample_rate || producer->base.bufsize != frames)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_output_init(&self->output, sample_rate, frames, &producer->alt_stream, &selected);
    if (status == ASIG_OK)
    {
        self->producer = producer;
    }

    return status;
}

asig_status asig_chen_lee_alt_init_from_server(
    asig_chen_lee_alt *self,
    const asig_server *server,
    const asig_chen_lee *producer,
    const asig_allocator *allocator
)
{
    return asig_chen_lee_alt_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        producer,
        allocator
    );
}

void asig_chen_lee_alt_process(asig_chen_lee_alt *self)
{
    asig_output_process(&self->output);
}

void asig_chen_lee_alt_destroy(asig_chen_lee_alt *self)
{
    if (!self)
    {
        return;
    }

    asig_output_destroy(&self->output);
    memset(self, 0, sizeof(*self));
}
