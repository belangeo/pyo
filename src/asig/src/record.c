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

#include "record.h"
#include "record_internal.h"

asig_status asig_record_set_inputs(asig_record *self, const asig_stream *const *inputs, size_t count)
{
    if (!self || count > INT_MAX || count > SIZE_MAX/sizeof(*inputs) || (count && !inputs))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (size_t i = 0; i < count; i++)
    {
        if (!asig_stream_is_valid(inputs[i],self->base.bufsize))
        {
            return ASIG_INVALID_ARGUMENT;
        }
    }

    const asig_stream **replacement = count ? self->base.allocator.alloc(
        self->base.allocator.context,
        count*sizeof(*replacement)
    ) : NULL;
    if (count && !replacement)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    if (count)
    {
        memcpy(replacement,inputs,count*sizeof(*replacement));
    }

    self->base.allocator.free(self->base.allocator.context,self->inputs);
    self->inputs = replacement;
    self->input_count = count;

    return ASIG_OK;
}

void asig_record_process(asig_record *self)
{
    if (self->count == self->buffering)
    {
        self->count = 0;
        memset(self->buffer,0,self->items*sizeof(*self->buffer));
    }

    size_t offset = (size_t)self->base.bufsize*self->channels*self->count;
    for (size_t j = 0; j < self->input_count; j++)
    {
        size_t channel = j%(size_t)self->channels;
        const asig_sample *input = self->inputs[j]->data;
        for (int i = 0; i < self->base.bufsize; i++)
        {
            self->buffer[(size_t)i*self->channels+channel+offset] += input[i];
        }
    }

    self->count++;
}

const asig_sample *asig_record_get_chunk(const asig_record *self, size_t *items)
{
    if (items)
    {
        *items = self && self->count == self->buffering ? self->items : 0;
    }

    return self && self->count == self->buffering ? self->buffer : NULL;
}

static void process_callback(void *object)
{
    asig_record_process(object);
}

asig_status asig_record_init(
    asig_record *self,
    double sample_rate,
    int frames,
    int channels,
    int buffering,
    const asig_stream *const *inputs,
    size_t input_count,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self,0,sizeof(*self));
    asig_status status = asig_object_init(&self->base,sample_rate,frames,&selected,process_callback,self);
    if (status != ASIG_OK)
    {
        return status;
    }

    if (channels <= 0 ||
        buffering <= 0 ||
        (size_t)frames > SIZE_MAX/(size_t)channels/(size_t)buffering/sizeof(asig_sample))
    {
        status = ASIG_INVALID_ARGUMENT;
        goto fail;
    }

    self->channels = channels;
    self->buffering = buffering;
    self->items = (size_t)frames*channels*buffering;
    self->buffer = selected.alloc(selected.context,self->items*sizeof(*self->buffer));
    if (!self->buffer)
    {
        status = ASIG_OUT_OF_MEMORY;
        goto fail;
    }

    memset(self->buffer,0,self->items*sizeof(*self->buffer));
    status = asig_record_set_inputs(self,inputs,input_count);
    if (status != ASIG_OK)
    {
        goto fail;
    }

    return ASIG_OK;
fail:
    asig_record_destroy(self);

    return status;
}

asig_status asig_record_init_from_server(
    asig_record *self,
    const asig_server *server,
    int channels,
    int buffering,
    const asig_stream *const *inputs,
    size_t input_count,
    const asig_allocator *allocator
)
{
    return asig_record_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size( server ) : 0,
        channels,
        buffering,
        inputs,
        input_count,
        allocator
    );
}

void asig_record_destroy(asig_record *self)
{
    if (!self)
    {
        return;
    }

    if (self->inputs)
    {
        self->base.allocator.free(self->base.allocator.context,self->inputs);
    }

    if (self->buffer)
    {
        self->base.allocator.free(self->base.allocator.context,self->buffer);
    }

    asig_object_destroy(&self->base);
    memset(self,0,sizeof(*self));
}
