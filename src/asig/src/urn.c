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

#include "urn.h"
#include "random_internal.h"

/* Advance the connected or owned RNG word. */
static uint32_t next_random(asig_urn *self)
{

    return asig_random_next(self->random_state ? self->random_state : &self->seed);
}

static void refill(asig_urn *self)
{
    self->last_value = random_integer(self->value);
    self->length = self->max;
    for (int i = 0; i < self->max; i++)
    {
        self->list[i] = i;
    }
}

static int kernel_choose(asig_urn *self)
{
    int x = 0;
    int value = 0;
    int i, pick;

    pick = next_random(self) % self->length;

    while (pick == self->last_value)
    {
        pick = next_random(self) % self->length;
    }

    for (i = 0; i < self->length; i++)
    {
        if (i != pick)
        {
            self->list[x++] = self->list[i];
        }
        else
        {
            value = self->list[i];
        }
    }

    self->length = x;
    self->last_value = -1;

    return value;
}

static void kernel_generate_i(asig_urn *self)
{
    int i;
    asig_sample fr = self->freq;
    asig_sample inc = fr / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->trigs_buffer[i] = 0.0;
        self->time += inc;

        if (self->time < 0.0)
        {
            self->time += 1.0;
        }
        else if (self->time >= 1.0)
        {
            self->time -= 1.0;
            self->value = (asig_sample)kernel_choose(self);

            if (self->length == 0)
            {
                self->trigs_buffer[i] = 1.0;
                refill(self);
            }
        }

        self->base.data[i] = self->value;
    }
}

static void kernel_generate_a(asig_urn *self)
{
    int i;
    asig_sample inc;
    asig_sample *fr = self->freq_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->trigs_buffer[i] = 0.0;
        inc = fr[i] / self->base.sr;
        self->time += inc;

        if (self->time < 0.0)
        {
            self->time += 1.0;
        }
        else if (self->time >= 1.0)
        {
            self->time -= 1.0;
            self->value = (asig_sample)kernel_choose(self);

            if (self->length == 0)
            {
                self->trigs_buffer[i] = 1.0;
                refill(self);
            }
        }

        self->base.data[i] = self->value;
    }
}

static void select_process(asig_urn *self)
{
    int procmode;
    procmode = (self->freq_stream != NULL);

    switch (procmode)
    {
        case 0:
            self->process = kernel_generate_i;
            break;

        case 1:
            self->process = kernel_generate_a;
            break;
    }

}

static void process_callback(void *object)
{
    asig_urn_process(object);
}

asig_status asig_urn_init(
    asig_urn *self,
    double sample_rate,
    int frames,
    int maximum,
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

    self->freq = 1;
    self->seed = 1;
    self->random_state = random_state;
    self->trigs_buffer = selected.alloc(selected.context,(size_t)frames*sizeof(asig_sample));
    if (!self->trigs_buffer)
    {
        asig_urn_destroy(self);
        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->trigs_buffer,0,(size_t)frames*sizeof(asig_sample));
    asig_stream_init(&self->trigger,frames,self->trigs_buffer,NULL,NULL);
    status = asig_urn_set_max(self,maximum);
    if (status != ASIG_OK)
    {
        asig_urn_destroy(self);
        return status;
    }

    select_process(self);
    asig_urn_reset(self);

    return ASIG_OK;
}

asig_status asig_urn_init_from_server(
    asig_urn *self,
    const asig_server *server,
    int maximum,
    uint32_t *random_state,
    const asig_allocator *allocator
)
{
    return asig_urn_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        maximum,
        random_state,
        allocator
    );
}

void asig_urn_process(asig_urn *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_urn_set_freq(asig_urn *self, double value, const asig_stream *source)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value) || (source && !asig_stream_is_valid(
        source,
        self->base.bufsize
    )))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = value;
    self->freq_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_urn_set_random_state(asig_urn *self, uint32_t *state)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->random_state = state;

    return ASIG_OK;
}

asig_status asig_urn_set_max(asig_urn *self, int maximum)
{
    if (!self || maximum < 2 || (size_t)maximum > SIZE_MAX/sizeof(int))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    int *replacement = self->base.allocator.alloc(self->base.allocator.context,(size_t)maximum*sizeof(*replacement));
    if (!replacement)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    self->base.allocator.free(self->base.allocator.context,self->list);
    self->list = replacement;
    self->max = maximum;
    refill(self);

    return ASIG_OK;
}

const asig_stream *asig_urn_get_trigger(const asig_urn *self)
{

    return self ? &self->trigger : NULL;
}

void asig_urn_reset(asig_urn *self)
{
    self->value = 0;
    self->time = 1;
    refill(self);
}

void asig_urn_destroy(asig_urn *self)
{
    if (!self)
    {
        return;
    }

    if (self->list)
    {
        self->base.allocator.free(self->base.allocator.context,self->list);
    }

    if (self->trigs_buffer)
    {
        self->base.allocator.free(self->base.allocator.context,self->trigs_buffer);
    }

    asig_object_destroy(&self->base);
    memset(self,0,sizeof(*self));
}
