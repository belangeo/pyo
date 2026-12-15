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

#include "mixer.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* One output route's target and ramp history, at sample precision. */
typedef struct
{
    asig_sample target;
    asig_sample last;
    asig_sample current;
    asig_sample step;
    int count;
} mixer_gain;

/* One insertion-ordered input and its fixed output gain array. */
struct asig_mixer_input
{
    struct asig_mixer_input *next;
    uint64_t key;
    const asig_stream *source;
    mixer_gain gains[];
};

static struct asig_mixer_input *find_input(const asig_mixer *self, uint64_t key)
{
    for (struct asig_mixer_input *entry = self->inputs; entry; entry = entry->next)
    {
        if (entry->key == key)
        {
            return entry;
        }
    }

    return NULL;
}

static void process_callback(void *object)
{
    asig_mixer_process(object);
}

asig_status asig_mixer_set_time(asig_mixer *self, double time)
{
    asig_sample converted = (asig_sample)time;
    double samples = self ? converted * self->base.sr : 0;
    if (!self || !self->base.samples || !isfinite(time) || time < 0 || !isfinite(samples) || samples > INT_MAX)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->time = converted;
    self->time_step = samples < 1 ? 1 : (int)samples;
    for (struct asig_mixer_input *entry = self->inputs; entry; entry = entry->next)
    {
        for (size_t k = 0; k < self->base.output_count; k++)
        {
            entry->gains[k].count = self->time_step - 1;
        }
    }

    return ASIG_OK;
}

asig_status asig_mixer_init(
    asig_mixer *self,
    double sample_rate,
    int frames,
    int outputs,
    double time,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (outputs < 1 || frames < 1 || outputs > INT_MAX / frames ||
        (size_t)outputs > (SIZE_MAX - sizeof(struct asig_mixer_input)) / sizeof(mixer_gain))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_multi_output_init(
        &self->base,
        sample_rate,
        frames,
        (size_t)outputs,
        &selected,
        process_callback,
        self
    );
    if (status != ASIG_OK)
    {
        return status;
    }

    status = asig_mixer_set_time(self, time);
    if (status != ASIG_OK)
    {
        asig_mixer_destroy(self);
    }

    return status;
}

asig_status asig_mixer_init_from_server(
    asig_mixer *self,
    const asig_server *server,
    int outputs,
    double time,
    const asig_allocator *allocator
)
{
    return asig_mixer_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        outputs,
        time,
        allocator
    );
}

asig_status asig_mixer_set_input(asig_mixer *self, uint64_t key, const asig_stream *input)
{
    if (!self || !self->base.samples || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    struct asig_mixer_input *entry = find_input(self, key);
    if (!entry)
    {
        entry = self->base.allocator.alloc(
            self->base.allocator.context,
            sizeof(*entry) + self->base.output_count * sizeof(mixer_gain)
        );
        if (!entry)
        {
            return ASIG_OUT_OF_MEMORY;
        }

        entry->next = NULL;
        entry->key = key;
        struct asig_mixer_input **tail = &self->inputs;
        while (*tail)
        {
            tail = &(*tail)->next;
        }
        *tail = entry;
    }

    entry->source = input;
    memset(entry->gains, 0, self->base.output_count * sizeof(mixer_gain));

    return ASIG_OK;
}

asig_status asig_mixer_remove_input(asig_mixer *self, uint64_t key)
{
    if (!self || !self->base.samples)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    struct asig_mixer_input **link = &self->inputs;
    while (*link && (*link)->key != key)
    {
        link = &(*link)->next;
    }

    if (!*link)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    struct asig_mixer_input *entry = *link;
    *link = entry->next;
    self->base.allocator.free(self->base.allocator.context, entry);

    return ASIG_OK;
}

asig_status asig_mixer_set_amp(asig_mixer *self, uint64_t key, size_t channel, double amplitude)
{
    if (!self || channel >= self->base.output_count || !isfinite(amplitude) || !isfinite((asig_sample)amplitude))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    struct asig_mixer_input *entry = find_input(self, key);
    if (!entry)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    entry->gains[channel].target = (asig_sample)amplitude;

    return ASIG_OK;
}

asig_status asig_mixer_get_amp(const asig_mixer *self, uint64_t key, size_t channel, double *amplitude)
{
    if (!self || !amplitude || channel >= self->base.output_count)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    struct asig_mixer_input *entry = find_input(self, key);
    if (!entry)
    {
        return ASIG_INVALID_ARGUMENT;
    }
    *amplitude = entry->gains[channel].target;

    return ASIG_OK;
}

void asig_mixer_process(asig_mixer *self)
{
    memset(self->base.samples, 0, self->base.output_count * (size_t)self->base.bufsize * sizeof(asig_sample));
    for (struct asig_mixer_input *entry = self->inputs; entry; entry = entry->next)
    {
        for (size_t k = 0; k < self->base.output_count; k++)
        {
            mixer_gain *gain = &entry->gains[k];
            if (gain->target != gain->last)
            {
                gain->count = 0;
                gain->step = (gain->target - gain->current) / self->time_step;
                gain->last = gain->target;
            }

            for (int i = 0; i < self->base.bufsize; i++)
            {
                if (gain->count == self->time_step - 1)
                {
                    gain->current = gain->target;
                    gain->count++;
                }
                else if (gain->count < self->time_step)
                {
                    gain->current += gain->step;
                    gain->count++;
                }

                self->base.samples[k * (size_t)self->base.bufsize + i] += entry->source->data[i] * gain->current;
            }
        }
    }
}

void asig_mixer_destroy(asig_mixer *self)
{
    if (!self)
    {
        return;
    }
    while (self->inputs)
    {
        struct asig_mixer_input *entry = self->inputs;
        self->inputs = entry->next;
        self->base.allocator.free(self->base.allocator.context, entry);
    }

    asig_multi_output_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}
