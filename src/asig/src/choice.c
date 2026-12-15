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

#include "choice.h"
#include "random_internal.h"

/* Draw a uniform value from the connected or owned RNG word. */
static asig_sample uniform(asig_choice *self)
{

    return asig_random_uniform(self->random_state ? self->random_state : &self->seed);
}

static void kernel_generate_i(asig_choice *self)
{
    int i;
    asig_sample inc;
    asig_sample fr = self->freq;
    inc = fr / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->time += inc;

        if (self->time < 0.0)
        {
            self->time += 1.0;
        }
        else if (self->time >= 1.0)
        {
            self->time -= 1.0;
            self->value = self->choice[random_choice_index(uniform(self), self->ch_size)];
        }

        self->base.data[i] = self->value;
    }
}

static void kernel_generate_a(asig_choice *self)
{
    int i;
    asig_sample inc;
    asig_sample *fr = self->freq_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        inc = fr[i] / self->base.sr;
        self->time += inc;

        if (self->time < 0.0)
        {
            self->time += 1.0;
        }
        else if (self->time >= 1.0)
        {
            self->time -= 1.0;
            self->value = self->choice[random_choice_index(uniform(self), self->ch_size)];
        }

        self->base.data[i] = self->value;
    }
}

static void select_process(asig_choice *self)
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
    asig_choice_process(object);
}

asig_status asig_choice_init(
    asig_choice *self,
    double sample_rate,
    int frames,
    const asig_sample *values,
    size_t count,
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
    status = asig_choice_set_choice(self,values,count);
    if (status != ASIG_OK)
    {
        asig_choice_destroy(self);
        return status;
    }

    select_process(self);
    asig_choice_reset(self);

    return ASIG_OK;
}

asig_status asig_choice_init_from_server(
    asig_choice *self,
    const asig_server *server,
    const asig_sample *values,
    size_t count,
    uint32_t *random_state,
    const asig_allocator *allocator
)
{
    return asig_choice_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        values,
        count,
        random_state,
        allocator
    );
}

void asig_choice_process(asig_choice *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_choice_set_freq(asig_choice *self, double value, const asig_stream *source)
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

asig_status asig_choice_set_random_state(asig_choice *self, uint32_t *state)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->random_state = state;

    return ASIG_OK;
}

asig_status asig_choice_set_choice(asig_choice *self, const asig_sample *values, size_t count)
{
    if (!self || !values || count == 0 || count > INT_MAX || count > SIZE_MAX/sizeof(asig_sample))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (size_t i = 0; i < count; i++)
    {
        if (!isfinite(values[i]))
        {
            return ASIG_INVALID_ARGUMENT;
        }
    }

    asig_sample *replacement = self->base.allocator.alloc(self->base.allocator.context,count*sizeof(*replacement));
    if (!replacement)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memcpy(replacement,values,count*sizeof(*replacement));
    self->base.allocator.free(self->base.allocator.context,self->choice);
    self->choice = replacement;
    self->ch_size = (int)count;

    return ASIG_OK;
}

void asig_choice_reset(asig_choice *self)
{
    self->value = 0;
    self->time = 1;
}

void asig_choice_destroy(asig_choice *self)
{
    if (!self)
    {
        return;
    }

    if (self->choice)
    {
        self->base.allocator.free(self->base.allocator.context,self->choice);
    }

    asig_object_destroy(&self->base);
    memset(self,0,sizeof(*self));
}
