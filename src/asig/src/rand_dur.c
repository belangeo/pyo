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

#include "rand_dur.h"
#include "random_internal.h"

/* Draw a uniform value from the connected or owned RNG word. */
static asig_sample uniform(asig_rand_dur *self)
{

    return asig_random_uniform(self->random_state ? self->random_state : &self->seed);
}

static void kernel_generate_ii(asig_rand_dur *self)
{
    int i;
    asig_sample range;
    asig_sample mi = self->min;
    asig_sample ma = self->max;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->time += self->inc;

        if (self->time < 0.0)
        {
            self->time += 1.0;
        }
        else if (self->time >= 1.0)
        {
            self->time -= 1.0;

            if (mi < 0.0)
            {
                mi = 0.0;
            }

            range = ma - mi;

            if (range < 0.0)
            {
                range = 0.0;
            }

            self->value = range *uniform(self) + mi;
            self->inc = (1.0 / self->value) / self->base.sr;
        }

        self->base.data[i] = self->value;
    }
}

static void kernel_generate_ai(asig_rand_dur *self)
{
    int i;
    asig_sample range, mi;
    asig_sample *min = self->min_stream->data;
    asig_sample ma = self->max;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->time += self->inc;

        if (self->time < 0.0)
        {
            self->time += 1.0;
        }
        else if (self->time >= 1.0)
        {
            self->time -= 1.0;
            mi = min[i];

            if (mi < 0.0)
            {
                mi = 0.0;
            }

            range = ma - mi;

            if (range < 0.0)
            {
                range = 0.0;
            }

            self->value = range *uniform(self) + mi;
            self->inc = (1.0 / self->value) / self->base.sr;
        }

        self->base.data[i] = self->value;
    }
}

static void kernel_generate_ia(asig_rand_dur *self)
{
    int i;
    asig_sample range;
    asig_sample mi = self->min;
    asig_sample *ma = self->max_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->time += self->inc;

        if (self->time < 0.0)
        {
            self->time += 1.0;
        }
        else if (self->time >= 1.0)
        {
            self->time -= 1.0;

            if (mi < 0.0)
            {
                mi = 0.0;
            }

            range = ma[i] - mi;

            if (range < 0.0)
            {
                range = 0.0;
            }

            self->value = range *uniform(self) + mi;
            self->inc = (1.0 / self->value) / self->base.sr;
        }

        self->base.data[i] = self->value;
    }
}

static void kernel_generate_aa(asig_rand_dur *self)
{
    int i;
    asig_sample range, mi;
    asig_sample *min = self->min_stream->data;
    asig_sample *ma = self->max_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->time += self->inc;

        if (self->time < 0.0)
        {
            self->time += 1.0;
        }
        else if (self->time >= 1.0)
        {
            self->time -= 1.0;
            mi = min[i];

            if (mi < 0.0)
            {
                mi = 0.0;
            }

            range = ma[i] - mi;

            if (range < 0.0)
            {
                range = 0.0;
            }

            self->value = range *uniform(self) + mi;
            self->inc = (1.0 / self->value) / self->base.sr;
        }

        self->base.data[i] = self->value;
    }
}

static void select_process(asig_rand_dur *self)
{
    int procmode;
    procmode = (self->min_stream != NULL) + (self->max_stream != NULL) * 10;

    switch (procmode)
    {
        case 0:
            self->process = kernel_generate_ii;
            break;

        case 1:
            self->process = kernel_generate_ai;
            break;

        case 10:
            self->process = kernel_generate_ia;
            break;

        case 11:
            self->process = kernel_generate_aa;
            break;
    }

}

static void process_callback(void *object)
{
    asig_rand_dur_process(object);
}

asig_status asig_rand_dur_init(
    asig_rand_dur *self,
    double sample_rate,
    int frames,
    uint32_t *random_state,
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

    self->min = 0.01;
    self->max = 1;
    self->seed = 1;
    self->random_state = random_state;
    select_process(self);
    asig_rand_dur_reset(self);

    return ASIG_OK;
}

asig_status asig_rand_dur_init_from_server(
    asig_rand_dur *self,
    const asig_server *server,
    uint32_t *random_state,
    const asig_allocator *allocator
)
{
    return asig_rand_dur_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        random_state,
        allocator
    );
}

void asig_rand_dur_process(asig_rand_dur *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_rand_dur_set_min(asig_rand_dur *self, double value, const asig_stream *source)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value) || (source && !asig_stream_is_valid(
        source,
        self->base.bufsize
    )))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->min = value;
    self->min_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_rand_dur_set_max(asig_rand_dur *self, double value, const asig_stream *source)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value) || (source && !asig_stream_is_valid(
        source,
        self->base.bufsize
    )))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->max = value;
    self->max_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_rand_dur_set_random_state(asig_rand_dur *self, uint32_t *state)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->random_state = state;

    return ASIG_OK;
}

void asig_rand_dur_reset(asig_rand_dur *self)
{
    asig_sample minimum = self->min_stream ? self->min_stream->data[0] : (asig_sample)self->min;
    asig_sample maximum = self->max_stream ? self->max_stream->data[0] : (asig_sample)self->max;
    self->value = (minimum+maximum)*.5;
    self->inc = self->value == 0 ? 0 : (1.0/self->value)/self->base.sr;
    self->time = 1;
}

void asig_rand_dur_destroy(asig_rand_dur *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self,0,sizeof(*self));
}
