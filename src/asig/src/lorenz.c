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

#include "lorenz.h"
#include "oscillator_internal.h"

/* Output normalization coefficient. */
static const asig_sample LORENZ_SCALE     = 0.044;

/* Output normalization coefficient. */
static const asig_sample LORENZ_ALT_SCALE = 0.0328;

static void lorenz_readframes_ii(asig_lorenz *self)
{
    asig_sample delta, pit, chao;
    int i;

    pit = self->pitch;
    chao = self->chaos;

    if (pit < 0.0)
    {
        pit = 1.0;
    }
    else if (pit > 1.0)
    {
        pit = 750.0;
    }
    else
    {
        pit = pit * 749.0 + 1.0;
    }

    delta = self->one_on_sr * pit;

    if (chao < 0.0)
    {
        chao = 0.5;
    }
    else if (chao > 1.0)
    {
        chao = 3.0;
    }
    else
    {
        chao = chao * 2.5 + 0.5;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->v_dx = self->p_a * (self->v_y - self->v_x);
        self->v_dy = self->v_x * (self->p_b - self->v_z) - self->v_y;
        self->v_dz = self->v_x * self->v_y - chao * self->v_z;

        self->v_x += self->v_dx * delta;
        self->v_y += self->v_dy * delta;
        self->v_z += self->v_dz * delta;

        self->base.data[i] = self->v_x * LORENZ_SCALE;
        self->alt_buffer[i] = self->v_y * LORENZ_ALT_SCALE;
    }
}

static void lorenz_readframes_ai(asig_lorenz *self)
{
    asig_sample delta, pit, chao;
    int i;

    const asig_sample *fr = self->pitch_stream->data;
    chao = self->chaos;

    if (chao < 0.0)
    {
        chao = 0.5;
    }
    else if (chao > 1.0)
    {
        chao = 3.0;
    }
    else
    {
        chao = chao * 2.5 + 0.5;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        pit = fr[i];

        if (pit < 0.0)
        {
            pit = 1.0;
        }
        else if (pit > 1.0)
        {
            pit = 750.0;
        }
        else
        {
            pit = pit * 749.0 + 1.0;
        }

        delta = self->one_on_sr * pit;
        self->v_dx = self->p_a * (self->v_y - self->v_x);
        self->v_dy = self->v_x * (self->p_b - self->v_z) - self->v_y;
        self->v_dz = self->v_x * self->v_y - chao * self->v_z;

        self->v_x += self->v_dx * delta;
        self->v_y += self->v_dy * delta;
        self->v_z += self->v_dz * delta;

        self->base.data[i] = self->v_x * LORENZ_SCALE;
        self->alt_buffer[i] = self->v_y * LORENZ_ALT_SCALE;
    }
}

static void lorenz_readframes_ia(asig_lorenz *self)
{
    asig_sample delta, pit, chao;
    int i;

    pit = self->pitch;
    const asig_sample *ch = self->chaos_stream->data;

    if (pit < 0.0)
    {
        pit = 1.0;
    }
    else if (pit > 1.0)
    {
        pit = 750.0;
    }
    else
    {
        pit = pit * 749.0 + 1.0;
    }

    delta = self->one_on_sr * pit;

    for (i = 0; i < self->base.bufsize; i++)
    {
        chao = ch[i];

        if (chao < 0.0)
        {
            chao = 0.5;
        }
        else if (chao > 1.0)
        {
            chao = 3.0;
        }
        else
        {
            chao = chao * 2.5 + 0.5;
        }

        self->v_dx = self->p_a * (self->v_y - self->v_x);
        self->v_dy = self->v_x * (self->p_b - self->v_z) - self->v_y;
        self->v_dz = self->v_x * self->v_y - chao * self->v_z;

        self->v_x += self->v_dx * delta;
        self->v_y += self->v_dy * delta;
        self->v_z += self->v_dz * delta;

        self->base.data[i] = self->v_x * LORENZ_SCALE;
        self->alt_buffer[i] = self->v_y * LORENZ_ALT_SCALE;
    }
}

static void lorenz_readframes_aa(asig_lorenz *self)
{
    asig_sample delta, pit, chao;
    int i;

    const asig_sample *fr = self->pitch_stream->data;
    const asig_sample *ch = self->chaos_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        pit = fr[i];

        if (pit < 0.0)
        {
            pit = 1.0;
        }
        else if (pit > 1.0)
        {
            pit = 750.0;
        }
        else
        {
            pit = pit * 749.0 + 1.0;
        }

        delta = self->one_on_sr * pit;

        chao = ch[i];

        if (chao < 0.0)
        {
            chao = 0.5;
        }
        else if (chao > 1.0)
        {
            chao = 3.0;
        }
        else
        {
            chao = chao * 2.5 + 0.5;
        }

        self->v_dx = self->p_a * (self->v_y - self->v_x);
        self->v_dy = self->v_x * (self->p_b - self->v_z) - self->v_y;
        self->v_dz = self->v_x * self->v_y - chao * self->v_z;

        self->v_x += self->v_dx * delta;
        self->v_y += self->v_dy * delta;
        self->v_z += self->v_dz * delta;

        self->base.data[i] = self->v_x * LORENZ_SCALE;
        self->alt_buffer[i] = self->v_y * LORENZ_ALT_SCALE;
    }
}

static void select_mode(asig_lorenz *self)
{
    if (self->pitch_stream == NULL && self->chaos_stream == NULL)
    {
        self->process = lorenz_readframes_ii;
    }

    if (self->pitch_stream != NULL && self->chaos_stream == NULL)
    {
        self->process = lorenz_readframes_ai;
    }

    if (self->pitch_stream == NULL && self->chaos_stream != NULL)
    {
        self->process = lorenz_readframes_ia;
    }

    if (self->pitch_stream != NULL && self->chaos_stream != NULL)
    {
        self->process = lorenz_readframes_aa;
    }

}

static void process_callback(void *object)
{
    asig_lorenz_process(object);
}

asig_status asig_lorenz_init(asig_lorenz *self, double sample_rate, int frames, const asig_allocator *allocator)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->pitch = 0.25;
    self->chaos = 0.5;
    self->p_a = 10.0;
    self->p_b = 28.0;
    self->v_dx = self->v_dy = self->v_dz = 0.0;
    self->v_x = self->v_y = self->v_z = 1.0;
    self->one_on_sr = 1.0 / self->base.sr;
    self->alt_buffer = self->base.allocator.alloc(self->base.allocator.context, (size_t)frames * sizeof(asig_sample));
    if (!self->alt_buffer)
    {
        asig_lorenz_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->alt_buffer, 0, (size_t)frames * sizeof(asig_sample));
    asig_stream_init(&self->alt_stream, frames, self->alt_buffer, NULL, NULL);
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_lorenz_init_from_server(asig_lorenz *self, const asig_server *server, const asig_allocator *allocator)
{
    return asig_lorenz_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_lorenz_process(asig_lorenz *self)
{
    self->process(self);

    self->base.postprocess(&self->base);
}

void asig_lorenz_destroy(asig_lorenz *self)
{
    if (!self)
    {
        return;
    }

    if (self->alt_buffer)
    {
        self->base.allocator.free(self->base.allocator.context, self->alt_buffer);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_lorenz_set_pitch(asig_lorenz *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->pitch = value;
    self->pitch_stream = source;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_lorenz_set_chaos(asig_lorenz *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->chaos = value;
    self->chaos_stream = source;
    select_mode(self);

    return ASIG_OK;
}
