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

#include "select.h"

#include <string.h>

void asig_select_process(asig_select *self)
{
    const asig_sample *input = self->input->data;
    for (int i = 0; i < self->base.bufsize; i++)
    {
        asig_sample value = input[i];
        self->base.data[i] = value == self->value && value != self->last_value ? 1 : 0;
        self->last_value = value;
    }

    self->base.postprocess(&self->base);
}

/* The scheduler carries only an opaque concrete owner pointer. */
static void process_callback(void *object)
{
    asig_select_process(object);
}

asig_status asig_select_init(
    asig_select *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int64_t value,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self,0,sizeof(*self));
    if (!asig_stream_is_valid(input,frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base,sample_rate,frames,&selected,process_callback,self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input = input;
    self->value = value;
    self->last_value = -99;

    return ASIG_OK;
}

asig_status asig_select_init_from_server(
    asig_select *self,
    const asig_server *server,
    const asig_stream *input,
    int64_t value,
    const asig_allocator *allocator
)
{
    return asig_select_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        value,
        allocator
    );
}

asig_status asig_select_set_input(asig_select *self, const asig_stream *input)
{
    if (!self || !asig_stream_is_valid(input,self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_select_set_value(asig_select *self, int64_t value)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->value = value;

    return ASIG_OK;
}

void asig_select_destroy(asig_select *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self,0,sizeof(*self));
}
