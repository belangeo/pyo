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

#include "control_read.h"
#include "record_internal.h"

asig_status asig_control_read_set_values(asig_control_read *self, const asig_sample *values, size_t count)
{
    if (!self || !values || !count || count > SIZE_MAX/sizeof(*values)-1)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_sample *replacement = self->base.allocator.alloc(self->base.allocator.context,(count+1)*sizeof(*replacement));
    if (!replacement)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memcpy(replacement,values,count*sizeof(*replacement));
    replacement[count] = replacement[count-1];
    self->base.allocator.free(self->base.allocator.context,self->values);
    self->values = replacement;
    self->size = count;
    self->count = self->time = 0;

    return ASIG_OK;
}

asig_status asig_control_read_set_rate(asig_control_read *self, int rate)
{
    int modulo = self ? record_period(self->base.sr,rate) : 0;
    if (!modulo)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->rate = rate;
    self->modulo = modulo;

    return ASIG_OK;
}

asig_status asig_control_read_set_interp(asig_control_read *self, int mode)
{
    asig_interpolation_fn interpolate = asig_interpolation_select(mode);
    if (!self || !interpolate)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->interp = mode;
    self->interpolate = interpolate;

    return ASIG_OK;
}

void asig_control_read_process(asig_control_read *self)
{
    asig_sample invmodulo = 1.0/self->modulo;
    if (!self->go)
    {
        asig_stream_stop(&self->base.stream);
    }

    for (int i = 0; i < self->base.bufsize; i++)
    {
        self->trigs_buffer[i] = 0;
        if (self->go)
        {
            uint64_t mod = self->time%(unsigned)self->modulo;
            asig_sample fraction = mod*invmodulo;
            self->base.data[i] = self->interpolate(self->values,self->count,fraction,self->size);
            if (mod == 0)
            {
                self->count++;
                if (self->count >= self->size-1)
                {
                    self->trigs_buffer[i] = 1;
                    if (self->loop)
                    {
                        self->count = 0;
                    }
                    else
                    {
                        self->go = 0;
                    }
                }
            }
        }
        else
        {
            self->base.data[i] = 0;
        }

        self->time++;
    }

    self->base.postprocess(&self->base);
}

void asig_control_read_reset(asig_control_read *self)
{
    self->count = self->time = 0;
    self->go = 1;
}

asig_status asig_control_read_set_loop(asig_control_read *self, int loop)
{
    if (!self || (loop != 0 && loop != 1))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->loop = loop;

    return ASIG_OK;
}

const asig_stream *asig_control_read_get_trigger(const asig_control_read *self)
{

    return self ? &self->trigger : NULL;
}

static void process_callback(void *object)
{
    asig_control_read_process(object);
}

asig_status asig_control_read_init(
    asig_control_read *self,
    double sample_rate,
    int frames,
    const asig_sample *values,
    size_t count,
    int rate,
    int loop,
    int interp,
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

    status = asig_control_read_set_values(self,values,count);
    if (status != ASIG_OK)
    {
        goto fail;
    }

    status = asig_control_read_set_rate(self,rate);
    if (status != ASIG_OK)
    {
        goto fail;
    }

    status = asig_control_read_set_interp(self,interp);
    if (status != ASIG_OK)
    {
        goto fail;
    }

    status = asig_control_read_set_loop(self,loop);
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
    asig_control_read_destroy(self);

    return status;
}

asig_status asig_control_read_init_from_server(
    asig_control_read *self,
    const asig_server *server,
    const asig_sample *values,
    size_t count,
    int rate,
    int loop,
    int interp,
    const asig_allocator *allocator
)
{
    return asig_control_read_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size( server ) : 0,
        values,
        count,
        rate,
        loop,
        interp,
        allocator
    );
}

void asig_control_read_destroy(asig_control_read *self)
{
    if (!self)
    {
        return;
    }

    if (self->values)
    {
        self->base.allocator.free(self->base.allocator.context,self->values);
    }

    if (self->trigs_buffer)
    {
        self->base.allocator.free(self->base.allocator.context,self->trigs_buffer);
    }

    asig_object_destroy(&self->base);
    memset(self,0,sizeof(*self));
}
