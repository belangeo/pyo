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

#include "notein_read.h"
#include "record_internal.h"

asig_status asig_notein_read_set_values(asig_notein_read *self, const asig_sample *values, size_t count)
{
    if (!self || !values || !count || count > SIZE_MAX/sizeof(*values))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_sample *replacement = self->base.allocator.alloc(self->base.allocator.context,count*sizeof(*replacement));
    if (!replacement)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memcpy(replacement,values,count*sizeof(*replacement));
    self->base.allocator.free(self->base.allocator.context,self->values);
    self->values = replacement;
    self->values_size = count;
    self->size = count < self->timestamps_size ? count : self->timestamps_size;
    self->count = self->time = 0;
    self->value = 0;

    return ASIG_OK;
}

asig_status asig_notein_read_set_timestamps(asig_notein_read *self, const int64_t *timestamps, size_t count)
{
    if (!self || !timestamps || !count || count > SIZE_MAX/sizeof(*timestamps))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    int64_t *replacement = self->base.allocator.alloc(self->base.allocator.context,count*sizeof(*replacement));
    if (!replacement)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memcpy(replacement,timestamps,count*sizeof(*replacement));
    self->base.allocator.free(self->base.allocator.context,self->timestamps);
    self->timestamps = replacement;
    self->timestamps_size = count;
    self->size = count < self->values_size ? count : self->values_size;
    self->count = self->time = 0;
    self->value = 0;

    return ASIG_OK;
}

void asig_notein_read_process(asig_notein_read *self)
{
    if (!self->go)
    {
        asig_stream_stop(&self->base.stream);
    }

    for (int i = 0; i < self->base.bufsize; i++)
    {
        self->trigs_buffer[i] = 0;
        if (self->go && self->count < self->size)
        {
            int64_t timestamp = self->timestamps[self->count];
            if (timestamp <= 0 || self->time >= (uint64_t)timestamp)
            {
                self->value = self->values[self->count++];
            }

            self->base.data[i] = self->value;
        }
        else
        {
            self->base.data[i] = 0;
        }

        if (self->count >= self->size)
        {
            self->trigs_buffer[i] = 1;
            if (self->loop)
            {
                self->time = self->count = 0;
            }
            else
            {
                self->go = 0;
            }
        }

        self->time++;
    }

    self->base.postprocess(&self->base);
}

void asig_notein_read_reset(asig_notein_read *self)
{
    self->count = self->time = 0;
    self->go = 1;
}

asig_status asig_notein_read_set_loop(asig_notein_read *self, int loop)
{
    if (!self || (loop != 0 && loop != 1))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->loop = loop;

    return ASIG_OK;
}

const asig_stream *asig_notein_read_get_trigger(const asig_notein_read *self)
{

    return self ? &self->trigger : NULL;
}

static void process_callback(void *object)
{
    asig_notein_read_process(object);
}

asig_status asig_notein_read_init(
    asig_notein_read *self,
    double sample_rate,
    int frames,
    const asig_sample *values,
    size_t value_count,
    const int64_t *timestamps,
    size_t timestamp_count,
    int loop,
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

    status = asig_notein_read_set_values(self,values,value_count);
    if (status != ASIG_OK)
    {
        goto fail;
    }

    status = asig_notein_read_set_timestamps(self,timestamps,timestamp_count);
    if (status != ASIG_OK)
    {
        goto fail;
    }

    status = asig_notein_read_set_loop(self,loop);
    if (status != ASIG_OK)
    {
        goto fail;
    }

    self->trigs_buffer = selected.alloc(selected.context,(size_t)frames*sizeof(*self->trigs_buffer));
    if (!self->trigs_buffer)
    {
        status = ASIG_OUT_OF_MEMORY;
        goto fail;
    }

    memset(self->trigs_buffer,0,(size_t)frames*sizeof(*self->trigs_buffer));
    asig_stream_init(&self->trigger,frames,self->trigs_buffer,NULL,NULL);
    self->go = 1;
    return ASIG_OK;
fail:
    asig_notein_read_destroy(self);

    return status;
}

asig_status asig_notein_read_init_from_server(
    asig_notein_read *self,
    const asig_server *server,
    const asig_sample *values,
    size_t value_count,
    const int64_t *timestamps,
    size_t timestamp_count,
    int loop,
    const asig_allocator *allocator
)
{
    return asig_notein_read_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size( server ) : 0,
        values,
        value_count,
        timestamps,
        timestamp_count,
        loop,
        allocator
    );
}

void asig_notein_read_destroy(asig_notein_read *self)
{
    if (!self)
    {
        return;
    }

    if (self->values)
    {
        self->base.allocator.free(self->base.allocator.context,self->values);
    }

    if (self->timestamps)
    {
        self->base.allocator.free(self->base.allocator.context,self->timestamps);
    }

    if (self->trigs_buffer)
    {
        self->base.allocator.free(self->base.allocator.context,self->trigs_buffer);
    }

    asig_object_destroy(&self->base);
    memset(self,0,sizeof(*self));
}
