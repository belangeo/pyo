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

#include "notein_rec.h"
#include "record_internal.h"

asig_status asig_notein_rec_set_inputs(asig_notein_rec *self, const asig_stream *pitch, const asig_stream *velocity)
{
    if (!self || !asig_stream_is_valid(pitch,self->base.bufsize) || !asig_stream_is_valid(velocity,self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->pitch = pitch;
    self->velocity = velocity;

    return ASIG_OK;
}

asig_status asig_notein_rec_prepare(asig_notein_rec *self)
{
    if (self->count > SIZE_MAX-(size_t)self->base.bufsize)
    {
        return self->status = ASIG_INVALID_ARGUMENT;
    }

    void *storage = self->events;
    self->status = record_reserve(
        &self->base,
        &storage,
        &self->capacity,
        self->count+self->base.bufsize,
        sizeof(*self->events)
    );
    self->events = storage;

    return self->status;
}

void asig_notein_rec_process(asig_notein_rec *self)
{
    if (self->capacity-self->count < (size_t)self->base.bufsize)
    {
        self->status = ASIG_OUT_OF_MEMORY;
        asig_stream_stop(&self->base.stream);
        return;
    }

    self->status = ASIG_OK;
    for (int i = 0; i < self->base.bufsize; i++)
    {
        asig_sample pitch = self->pitch->data[i];
        asig_sample velocity = self->velocity->data[i];
        if (pitch != self->last_pitch || velocity != self->last_velocity)
        {
            self->last_pitch = pitch;
            self->last_velocity = velocity;
            asig_notein_event *event = &self->events[self->count++];
            event->pitch = pitch;
            event->velocity = velocity;
            event->seconds = (float)self->time/self->base.sr;
        }

        self->time++;
    }
}

void asig_notein_rec_reset(asig_notein_rec *self)
{
    self->time = 0;
}

static void process_callback(void *object)
{
    asig_notein_rec_process(object);
}

asig_status asig_notein_rec_init(
    asig_notein_rec *self,
    double sample_rate,
    int frames,
    const asig_stream *pitch,
    const asig_stream *velocity,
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

    status = asig_notein_rec_set_inputs(self,pitch,velocity);
    if (status != ASIG_OK)
    {
        goto fail;
    }

    status = asig_notein_rec_prepare(self);
    if (status != ASIG_OK)
    {
        goto fail;
    }

    return ASIG_OK;
fail:
    asig_notein_rec_destroy(self);

    return status;
}

asig_status asig_notein_rec_init_from_server(
    asig_notein_rec *self,
    const asig_server *server,
    const asig_stream *pitch,
    const asig_stream *velocity,
    const asig_allocator *allocator
)
{
    return asig_notein_rec_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size( server ) : 0,
        pitch,
        velocity,
        allocator
    );
}

void asig_notein_rec_destroy(asig_notein_rec *self)
{
    if (!self)
    {
        return;
    }

    if (self->events)
    {
        self->base.allocator.free(self->base.allocator.context,self->events);
    }

    asig_object_destroy(&self->base);
    memset(self,0,sizeof(*self));
}
