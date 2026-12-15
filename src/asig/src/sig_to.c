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

#include "sig_to.h"
#include "sig_internal.h"

static void generate(asig_sig_to *self)
{
    int i;
    asig_sample value, time;

    if (self->value_stream == NULL)
    {
        value = self->value;

        if (value != self->last_value)
        {
            if (self->time_stream == NULL)
            {
                time = self->time;
            }
            else
            {
                time = self->time_stream->data[0];
            }

            self->time_count = 0;
            self->last_value = value;
            if (!sig_steps(time,self->base.sr,&self->time_step))
            {
                self->time_step = 0;
            }

            if (self->time_step > 0)
            {
                self->step_val = (value - self->current_value) / self->time_step;
            }
        }

        if (self->time_step <= 0)
        {
            for (i = 0; i < self->base.bufsize; i++)
            {
                self->base.data[i] = self->current_value = self->last_value = value;
            }
        }
        else
        {
            for (i = 0; i < self->base.bufsize; i++)
            {
                if (self->time_count == (self->time_step - 1))
                {
                    self->current_value = value;
                    self->time_count++;
                }
                else if (self->time_count < self->time_step)
                {
                    self->current_value += self->step_val;
                    self->time_count++;
                }

                self->base.data[i] = self->current_value;
            }
        }
    }
    else
    {
        asig_sample *vals = self->value_stream->data;

        for (i = 0; i < self->base.bufsize; i++)
        {
            value = vals[i];

            if (value != self->last_value)
            {
                if (self->time_stream == NULL)
                {
                    time = self->time;
                }
                else
                {
                    time = self->time_stream->data[i];
                }

                self->time_count = 0;
                self->last_value = value;
                if (!sig_steps(time,self->base.sr,&self->time_step))
            {
                self->time_step = 0;
            }

                if (self->time_step > 0)
                {
                    self->step_val = (value - self->current_value) / self->time_step;
                }
            }

            if (self->time_step <= 0)
            {
                self->base.data[i] = self->current_value = self->last_value = value;
            }
            else
            {
                if (self->time_count == (self->time_step - 1))
                {
                    self->current_value = value;
                    self->time_count++;
                }
                else if (self->time_count < self->time_step)
                {
                    self->current_value += self->step_val;
                    self->time_count++;
                }

                self->base.data[i] = self->current_value;
            }
        }
    }
}

void asig_sig_to_process(asig_sig_to *self)
{
    generate(self);
    self->base.postprocess(&self->base);
}

/* Native scheduling callback carries an opaque concrete owner. */
static void process_callback(void *object)
{
    asig_sig_to_process(object);
}

asig_status asig_sig_to_init(
    asig_sig_to *self,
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

    return ASIG_OK;
}

asig_status asig_sig_to_init_from_server(
    asig_sig_to *self,
    const asig_server *server,
    double initial,
    const asig_allocator *allocator
)
{
    return asig_sig_to_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size( server ) : 0,
        initial,
        allocator
    );
}

asig_status asig_sig_to_set_value(asig_sig_to *self, double value, const asig_stream *source)
{
    if (!self || (source && !asig_stream_is_valid(source,self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->value = value;
    self->value_stream = source;

    return ASIG_OK;
}

asig_status asig_sig_to_set_time(asig_sig_to *self, double value, const asig_stream *source)
{
    if (!self || (source && !asig_stream_is_valid(source,self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    int64_t steps;
    if (!source && !sig_steps((asig_sample)value,self->base.sr,&steps))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->time = value;
    self->time_stream = source;

    return ASIG_OK;
}

void asig_sig_to_destroy(asig_sig_to *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self,0,sizeof(*self));
}
