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

#include "var_port.h"
#include "sig_internal.h"

/* Generate a complete raw block and dispatch completion before output arithmetic. */
void asig_var_port_process(asig_var_port *self)
{
    if (self->value != self->last_value || self->time != self->last_time)
    {
        self->flag = 1;
        self->time_count = 0;
        self->step_val = (self->value-self->current_value)/(self->time_step+1);
        self->last_value = self->value;
        self->last_time = self->time;
    }

    if (self->flag)
    {
        for (int i = 0; i < self->base.bufsize; i++)
        {
            if (self->time_count >= self->time_step)
            {
                self->current_value = self->value;
            }
            else
            {
                self->current_value += self->step_val;
            }

            if (self->time_count < INT64_MAX)
            {
                self->time_count++;
            }

            self->base.data[i] = self->current_value;
        }
    }
    else
    {
        for (int i = 0; i < self->base.bufsize; i++)
        {
            self->base.data[i] = self->current_value;
        }
    }

    if (self->time_count >= self->timeout && self->flag)
    {
        self->flag = 0;
        if (self->callback)
        {
            self->callback(self->object);
        }
    }

    self->base.postprocess(&self->base);
}

/* Native scheduling callback carries an opaque concrete owner. */
static void process_callback(void *object)
{
    asig_var_port_process(object);
}

asig_status asig_var_port_init(
    asig_var_port *self,
    double sample_rate,
    int frames,
    double initial,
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

    self->time = .025;
    self->current_value = self->last_value = (asig_sample)initial;
    for (int i = 0; i < frames; i++)
    {
        self->base.data[i] = (asig_sample)initial;
    }

    self->last_time = self->time;
    self->flag = 1;

    return ASIG_OK;
}

asig_status asig_var_port_init_from_server(
    asig_var_port *self,
    const asig_server *server,
    double initial,
    const asig_allocator *allocator
)
{
    return asig_var_port_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size( server ) : 0,
        initial,
        allocator
    );
}

asig_status asig_var_port_set_value(asig_var_port *self, double value)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->value = (asig_sample)value;

    return ASIG_OK;
}

asig_status asig_var_port_set_time(asig_var_port *self, double value)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_sample time = (asig_sample)value;
    int64_t steps, timeout;
    if (!sig_steps(time,self->base.sr,&steps) || !sig_steps(time+0.1,self->base.sr,&timeout))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->time = time;
    self->time_step = steps;
    self->timeout = timeout;

    return ASIG_OK;
}

asig_status asig_var_port_set_callback(asig_var_port *self, asig_var_port_callback callback, void *object)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->callback = callback;
    self->object = object;

    return ASIG_OK;
}

void asig_var_port_destroy(asig_var_port *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self,0,sizeof(*self));
}
