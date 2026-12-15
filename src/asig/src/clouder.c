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

#include "clouder.h"

#include <limits.h>
#include <math.h>
#include <string.h>

static void clouder_generate_i(asig_clouder *self)
{
    int i;
    asig_sample rnd;

    asig_sample dens = self->density;

    if (dens <= 0.0)
    {
        dens = 0.0;
    }

    else if (dens > self->base.sr)
    {
        dens = self->base.sr;
    }

    for (i = 0; i < (self->poly * self->base.bufsize); i++)
    {
        self->buffer_streams[i] = 0.0;
    }

    dens *= 0.5;

    for (i = 0; i < self->base.bufsize; i++)
    {
        rnd = asig_random_uniform(self->random_state) * self->base.sr;

        if (rnd < dens)
        {
            self->buffer_streams[i + self->voice_count++ * self->base.bufsize] = 1.0;

            if (self->voice_count == self->poly)
            {
                self->voice_count = 0;
            }

        }
    }
}

static void clouder_generate_a(asig_clouder *self)
{
    asig_sample dens;
    int i;
    asig_sample rnd;

    const asig_sample *density = self->density_stream->data;

    for (i = 0; i < (self->poly * self->base.bufsize); i++)
    {
        self->buffer_streams[i] = 0.0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        dens = density[i];

        if (dens <= 0.0)
        {
            dens = 0.0;
        }

        else if (dens > self->base.sr)
        {
            dens = self->base.sr;
        }

        dens *= 0.5;
        rnd = asig_random_uniform(self->random_state) * self->base.sr;

        if (rnd < dens)
        {
            self->buffer_streams[i + self->voice_count++ * self->base.bufsize] = 1.0;

            if (self->voice_count == self->poly)
            {
                self->voice_count = 0;
            }

        }
    }
}

static void select_kernel(asig_clouder *self)
{
    self->kernel = self->density_stream ? clouder_generate_a : clouder_generate_i;
}

void asig_clouder_process(asig_clouder *self)
{
    self->kernel(self);
}

static void process_callback(void *object)
{
    asig_clouder_process(object);
}

void asig_clouder_destroy(asig_clouder *self)
{
    if (!self)
    {
        return;
    }

    asig_multi_output_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_clouder_set_density(asig_clouder *self, double value, const asig_stream *source)
{
    if (!self || !self->base.samples || (source ? !asig_stream_is_valid(source, self->base.bufsize) : (0)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->density = value;
    self->density_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

const asig_stream *asig_clouder_get_output(const asig_clouder *self, int component, int channel)
{
    if (!self || component < 0 || component >= 1 || channel < 0 || channel >= self->poly)
    {
        return NULL;
    }

    return asig_multi_output_get_output(&self->base, (size_t)component * self->poly + channel);
}

void asig_clouder_set_random_state(asig_clouder *self, uint32_t *state)
{
    self->random_state = state ? state : &self->random_seed;
}

asig_status asig_clouder_init(
    asig_clouder *self,
    double sample_rate,
    int frames,
    int poly,
    uint32_t *random_state,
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
        !asig_multi_output_size_is_valid(frames, (size_t)poly * 1))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_multi_output_init(
        &self->base,
        sample_rate,
        frames,
        (size_t)poly * 1,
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
    self->density = 10.0;
    self->random_seed = 1;
    self->random_state = random_state ? random_state : &self->random_seed;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_clouder_init_from_server(
    asig_clouder *self,
    const asig_server *server,
    int poly,
    uint32_t *random_state,
    const asig_allocator *allocator
)
{
    return asig_clouder_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        poly,
        random_state,
        allocator
    );
}
