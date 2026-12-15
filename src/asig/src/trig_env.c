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

#include "trig_env.h"

#include <float.h>
#include <math.h>
#include <string.h>

/* Largest finite representable sample, used before narrowing duration controls. */
#ifdef ASIG_USE_DOUBLE
#define TRIG_ENV_SAMPLE_MAX DBL_MAX
#else
#define TRIG_ENV_SAMPLE_MAX FLT_MAX
#endif // ASIG_USE_DOUBLE

static void trig_env_callback(void *object)
{
    asig_trig_env_process(object);
}

static void trig_env_expire(void *object)
{
    asig_trig_env_stop(object);
}

asig_status asig_trig_env_init(
    asig_trig_env *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_table *table,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_stream_is_valid(input, frames) || !table || !table->data ||
        !asig_table_size_is_valid(table->size))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, trig_env_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->triggers = self->base.allocator.alloc(self->base.allocator.context, (size_t)frames * sizeof(asig_sample));
    if (!self->triggers)
    {
        asig_trig_env_destroy(self);
        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->triggers, 0, (size_t)frames * sizeof(asig_sample));

    asig_stream_init(&self->completion, frames, self->triggers, NULL, NULL);

    self->base.stream.on_duration = trig_env_expire;
    self->input = input;
    self->table = table;
    self->dur = 1;
    self->current_dur = sample_rate <= TRIG_ENV_SAMPLE_MAX ? (asig_sample)sample_rate : 0;

    asig_trig_env_set_interp(self, ASIG_INTERPOLATION_LINEAR);

    return ASIG_OK;
}

asig_status asig_trig_env_init_from_server(
    asig_trig_env *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_table *table,
    const asig_allocator *allocator
)
{
    return asig_trig_env_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        table,
        allocator
    );
}

void asig_trig_env_destroy(asig_trig_env *self)
{
    if (!self)
    {
        return;
    }

    if (self->triggers)
    {
        self->base.allocator.free(self->base.allocator.context, self->triggers);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_trig_env_set_input(asig_trig_env *self, const asig_stream *input)
{
    if (!self || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_trig_env_set_table(asig_trig_env *self, const asig_table *table)
{
    if (!self || !table || !table->data || !asig_table_size_is_valid(table->size))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->table = table;

    return ASIG_OK;
}

asig_status asig_trig_env_set_dur(asig_trig_env *self, double value)
{
    if (!self || !isfinite(value))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->dur = value;
    self->dur_stream = NULL;

    return ASIG_OK;
}

asig_status asig_trig_env_set_dur_stream(asig_trig_env *self, const asig_stream *source)
{
    if (!self || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->dur_stream = source;

    return ASIG_OK;
}

asig_status asig_trig_env_set_interp(asig_trig_env *self, int mode)
{
    asig_interpolation_fn interpolate = asig_interpolation_select(mode);
    if (!self || !interpolate)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->interp = mode == 0 ? ASIG_INTERPOLATION_LINEAR : mode;
    self->interpolate = interpolate;

    return ASIG_OK;
}

/* Reset and latch playback only on a unit input sample. */
static void trig_env_latch(asig_trig_env *self, int sample, size_t size)
{
    double duration = self->dur_stream ? (double)self->dur_stream->data[sample] : self->dur;
    self->pointer_pos = 0;
    self->current_dur = 0;
    self->inc = 0;
    self->active = 0;
    if (!isfinite(duration) || fabs(duration) > TRIG_ENV_SAMPLE_MAX)
    {
        return;
    }

    asig_sample dur = (asig_sample)duration;
    double samples = self->base.sr * dur;
    if (!isfinite(samples) || fabs(samples) > TRIG_ENV_SAMPLE_MAX)
    {
        return;
    }

    self->current_dur = (asig_sample)samples;
    if (isfinite(self->current_dur) && self->current_dur > 0)
    {
        self->inc = (asig_sample)size / self->current_dur;
        if (isfinite(self->inc) && self->inc > 0)
        {
            self->active = 1;
            return;
        }
    }

    self->current_dur = 0;
    self->inc = 0;
}

void asig_trig_env_process(asig_trig_env *self)
{
    size_t size = self->table->size;
    const asig_sample *data = self->table->data;
    for (int i = 0; i < self->base.bufsize; i++)
    {
        self->triggers[i] = 0;
        self->base.data[i] = 0;
        if (self->input->data[i] == 1)
        {
            trig_env_latch(self, i, size);
        }

        if (!self->active)
        {
            continue;
        }

        if (self->pointer_pos > (double)size)
        {
            self->triggers[i] = 1;
            self->active = 0;
            continue;
        }

        size_t index = (size_t)self->pointer_pos;
        asig_sample fraction = (asig_sample)(self->pointer_pos - (double)index);
        self->base.data[i] = self->interpolate(data, index, fraction, size);
        self->pointer_pos += self->inc;
        if (self->pointer_pos > (double)size)
        {
            self->triggers[i] = 1;
            self->active = 0;
        }
    }

    self->base.postprocess(&self->base);
}

void asig_trig_env_play(asig_trig_env *self)
{
    asig_object_play(&self->base);
}

void asig_trig_env_stop(asig_trig_env *self)
{
    asig_object_stop(&self->base);
    memset(self->triggers, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
}

asig_stream *asig_trig_env_get_stream(asig_trig_env *self)
{
    return &self->base.stream;
}

const asig_stream *asig_trig_env_get_completion(asig_trig_env *self)
{
    return &self->completion;
}
