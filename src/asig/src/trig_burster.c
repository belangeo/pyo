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

#include "trig_burster.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Preserve sample-precision geometric powers. */
#ifdef ASIG_USE_DOUBLE
#define METRO_POW pow
#else
#define METRO_POW powf
#endif // ASIG_USE_DOUBLE

static void trig_burster_generate_i(asig_trig_burster *self)
{
    int i, j;

    const asig_sample *in = self->input_stream->data;

    for (i = 0; i < (self->poly * self->base.bufsize); i++)
    {
        self->buffer_streams[i] = self->end_buffer_streams[i] = 0.0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (in[i] == 1.0)
        {
            self->flag = 1;
            self->current_count = 0;
            self->a_time = self->target_time = self->current_time = self->time;
            self->a_count = self->count;
            self->a_expand = self->expand;
            self->a_ampfade = self->ampfade;
        }

        if (self->flag == 1)
        {
            if (self->current_time >= self->target_time)
            {
                self->current_time -= self->target_time;
                self->target_time = self->a_time * METRO_POW(self->a_expand, self->current_count);
                self->current_tap[self->voice_count] = self->current_count;
                self->current_amp[self->voice_count] = METRO_POW(self->a_ampfade, self->current_count);
                self->current_dur[self->voice_count] = self->target_time;
                self->buffer_streams[i + self->voice_count * self->base.bufsize] = 1.0;
                self->current_count++;

                if (self->current_count == (self->a_count - 1))
                {
                    self->end_buffer_streams[i + self->voice_count * self->base.bufsize] = 1.0;
                }

                if (self->current_count == self->a_count)
                {
                    self->flag = 0;
                }

                self->voice_count++;

                if (self->voice_count == self->poly)
                {
                    self->voice_count = 0;
                }

            }

            self->current_time += self->sample_to_sec;
        }

        for (j = 0; j < self->poly; j++)
        {
            self->tap_buffer_streams[i + j * self->base.bufsize] = (asig_sample)self->current_tap[j];
            self->amp_buffer_streams[i + j * self->base.bufsize] = self->current_amp[j];
            self->dur_buffer_streams[i + j * self->base.bufsize] = self->current_dur[j];
        }
    }
}

static void select_kernel(asig_trig_burster *self)
{
    self->kernel = trig_burster_generate_i;
}

void asig_trig_burster_process(asig_trig_burster *self)
{
    self->kernel(self);
}

static void process_callback(void *object)
{
    asig_trig_burster_process(object);
}

void asig_trig_burster_destroy(asig_trig_burster *self)
{
    if (!self)
    {
        return;
    }

    if (self->current_tap)
    {
        self->base.allocator.free(self->base.allocator.context, self->current_tap);
    }

    if (self->current_amp)
    {
        self->base.allocator.free(self->base.allocator.context, self->current_amp);
    }

    if (self->current_dur)
    {
        self->base.allocator.free(self->base.allocator.context, self->current_dur);
    }

    asig_multi_output_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

const asig_stream *asig_trig_burster_get_output(const asig_trig_burster *self, int component, int channel)
{
    if (!self || component < 0 || component >= 5 || channel < 0 || channel >= self->poly)
    {
        return NULL;
    }

    return asig_multi_output_get_output(&self->base, (size_t)component * self->poly + channel);
}

asig_status asig_trig_burster_set_time(asig_trig_burster *self, asig_sample value)
{
    if (!self || !self->base.samples || !isfinite(value))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->time = value < .01 ? .01 : value;

    return ASIG_OK;
}

asig_status asig_trig_burster_set_count(asig_trig_burster *self, int value)
{
    if (!self || !self->base.samples)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->count = value < 1 ? 1 : value;

    return ASIG_OK;
}

asig_status asig_trig_burster_set_expand(asig_trig_burster *self, asig_sample value)
{
    if (!self || !self->base.samples || !isfinite(value))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->expand = value < .1 ? .1 : value;

    return ASIG_OK;
}

asig_status asig_trig_burster_set_ampfade(asig_trig_burster *self, asig_sample value)
{
    if (!self || !self->base.samples || !isfinite(value))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->ampfade = value < .1 ? .1 : value;

    return ASIG_OK;
}

asig_status asig_trig_burster_set_input(asig_trig_burster *self, const asig_stream *input)
{
    if (!self || !self->base.samples || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input_stream = input;

    return ASIG_OK;
}

asig_status asig_trig_burster_init(
    asig_trig_burster *self,
    double sample_rate,
    int frames,
    int poly,
    const asig_stream *input,
    asig_sample time,
    int count,
    asig_sample expand,
    asig_sample ampfade,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (poly <= 0 ||
        frames <= 0 ||
        poly > INT_MAX / frames ||
        (size_t)poly > SIZE_MAX / 5 ||
        !asig_multi_output_size_is_valid(frames, (size_t)poly * 5) ||
        !asig_stream_is_valid(input, frames) ||
        count < 1 ||
        !isfinite(time) ||
        !isfinite(expand) ||
        !isfinite(ampfade))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_multi_output_init(
        &self->base,
        sample_rate,
        frames,
        (size_t)poly * 5,
        &selected,
        process_callback,
        self
    );
    if (status != ASIG_OK)
    {
        return status;
    }

    self->poly = poly;
    self->buffer_streams = self->base.samples + (size_t)0 * poly * frames;
    self->tap_buffer_streams = self->base.samples + (size_t)1 * poly * frames;
    self->amp_buffer_streams = self->base.samples + (size_t)2 * poly * frames;
    self->dur_buffer_streams = self->base.samples + (size_t)3 * poly * frames;
    self->end_buffer_streams = self->base.samples + (size_t)4 * poly * frames;
    self->sample_to_sec = 1. / sample_rate;
    self->input_stream = input;
    self->time = self->a_time = time;
    self->count = self->a_count = count;
    self->expand = self->a_expand = expand;
    self->ampfade = self->a_ampfade = ampfade;
    self->current_time = -1.;
    self->current_tap = selected.alloc(selected.context, (size_t)poly * sizeof(int));
    if (!self->current_tap)
    {
        asig_trig_burster_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->current_tap, 0, (size_t)poly * sizeof(int));
    self->current_amp = selected.alloc(selected.context, (size_t)poly * sizeof(asig_sample));
    if (!self->current_amp)
    {
        asig_trig_burster_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->current_amp, 0, (size_t)poly * sizeof(asig_sample));
    self->current_dur = selected.alloc(selected.context, (size_t)poly * sizeof(asig_sample));
    if (!self->current_dur)
    {
        asig_trig_burster_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->current_dur, 0, (size_t)poly * sizeof(asig_sample));
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_trig_burster_init_from_server(
    asig_trig_burster *self,
    const asig_server *server,
    int poly,
    const asig_stream *input,
    asig_sample time,
    int count,
    asig_sample expand,
    asig_sample ampfade,
    const asig_allocator *allocator
)
{
    return asig_trig_burster_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        poly,
        input,
        time,
        count,
        expand,
        ampfade,
        allocator
    );
}
