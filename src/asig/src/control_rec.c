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

#include "control_rec.h"
#include "record_internal.h"

asig_status asig_control_rec_set_input(asig_control_rec *self, const asig_stream *input)
{
    if (!self || !asig_stream_is_valid(input,self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_control_rec_prepare(asig_control_rec *self)
{
    if (self->size)
    {
        return self->status = ASIG_OK;
    }

    size_t needed = (size_t)self->base.bufsize/self->modulo+1;
    if (self->count > SIZE_MAX-needed)
    {
        return self->status = ASIG_INVALID_ARGUMENT;
    }

    void *storage = self->buffer;
    self->status = record_reserve(&self->base,&storage,&self->capacity,self->count+needed,sizeof(*self->buffer));
    self->buffer = storage;

    return self->status;
}

void asig_control_rec_process(asig_control_rec *self)
{
    if (!self->size && self->capacity-self->count < (size_t)self->base.bufsize/self->modulo+1)
    {
        self->status = ASIG_OUT_OF_MEMORY;
        asig_stream_stop(&self->base.stream);
        return;
    }

    self->status = ASIG_OK;
    for (int i = 0; i < self->base.bufsize; i++)
    {
        if (self->time%(unsigned)self->modulo == 0 && (!self->size || self->count < self->size))
        {
            self->buffer[self->count++] = self->input->data[i];
        }

        self->time++;
        if (self->size && self->count >= self->size)
        {
            asig_stream_stop(&self->base.stream);
        }
    }
}

void asig_control_rec_reset(asig_control_rec *self)
{
    self->time = 0;
    if (self->size)
    {
        self->count = 0;
    }
}

static void process_callback(void *object)
{
    asig_control_rec_process(object);
}

asig_status asig_control_rec_init(
    asig_control_rec *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int rate,
    double duration,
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

    self->modulo = record_period(sample_rate,rate);
    if (!self->modulo || !isfinite(duration) || !isfinite((asig_sample)duration) || duration < 0)
    {
        status = ASIG_INVALID_ARGUMENT;
        goto fail;
    }

    self->rate = rate;
    self->duration = (asig_sample)duration;
    status = asig_control_rec_set_input(self,input);
    if (status != ASIG_OK)
    {
        goto fail;
    }

    if (self->duration > 0)
    {
        asig_sample length = self->duration*rate+1;
        if (!isfinite(length) || length < 1 || (long double)length >= SIZE_MAX/sizeof(*self->buffer))
        {
            status = ASIG_INVALID_ARGUMENT;
            goto fail;
        }

        self->size = self->capacity = (size_t)length;
        self->buffer = selected.alloc(selected.context,self->size*sizeof(*self->buffer));
        if (!self->buffer)
        {
            status = ASIG_OUT_OF_MEMORY;
            goto fail;
        }

        memset(self->buffer,0,self->size*sizeof(*self->buffer));
    }
    else
    {
        status = asig_control_rec_prepare(self);
    }

    if (status != ASIG_OK)
    {
        goto fail;
    }

    return ASIG_OK;
fail:
    asig_control_rec_destroy(self);

    return status;
}

asig_status asig_control_rec_init_from_server(
    asig_control_rec *self,
    const asig_server *server,
    const asig_stream *input,
    int rate,
    double duration,
    const asig_allocator *allocator
)
{
    return asig_control_rec_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size( server ) : 0,
        input,
        rate,
        duration,
        allocator
    );
}

void asig_control_rec_destroy(asig_control_rec *self)
{
    if (!self)
    {
        return;
    }

    if (self->buffer)
    {
        self->base.allocator.free(self->base.allocator.context,self->buffer);
    }

    asig_object_destroy(&self->base);
    memset(self,0,sizeof(*self));
}
