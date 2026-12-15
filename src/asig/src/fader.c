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

#include "fader.h"

#include <math.h>
#include <string.h>

/* Preserve original sample-precision exponentiation. */
#ifdef ASIG_USE_DOUBLE
#define ENVELOPE_POW pow
#else
#define ENVELOPE_POW powf
#endif // ASIG_USE_DOUBLE

static void generate_auto(asig_fader *self)
{
    asig_sample val, iatt, irel;
    int i;

    iatt = 1.0 / self->attack;
    irel = 1.0 / self->release;

    if (self->ended == 1)
    {
        asig_fader_abort(self);
        return;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->triggers[i] = 0.0;

        if (self->current_time <= self->attack)
        {
            val = self->current_time * iatt * (1.0 - self->offset) + self->offset;
        }
        else if (self->current_time > self->duration)
        {
            if (self->ended == 0)
            {
                self->triggers[i] = 1.0;
            }

            val = 0.;
            self->ended = 1;
        }
        else if (self->current_time >= (self->duration - self->release))
        {
            val = (self->duration - self->current_time) * irel;
        }
        else
        {
            val = 1.;
        }

        self->base.data[i] = self->current_val = val;
        self->current_time += self->sample_to_sec;
    }

    if (self->exp != 1.0)
    {
        for (i = 0; i < self->base.bufsize; i++)
        {
            self->base.data[i] = ENVELOPE_POW(self->base.data[i], self->exp);
        }
    }
}

static void generate_wait(asig_fader *self)
{
    asig_sample val, iatt, irel;
    int i;

    iatt = 1.0 / self->attack;
    irel = 1.0 / self->release;

    if (self->fade_mode == 1 && self->ended == 1)
    {
        asig_fader_abort(self);
        return;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->triggers[i] = 0.0;

        if (self->fade_mode == 0)
        {
            if (self->current_time <= self->attack)
            {
                val = self->current_time * iatt * (1.0 - self->offset) + self->offset;
            }
            else
            {
                val = 1.;
            }

            self->top_value = val;
        }
        else
        {
            if (self->current_time <= self->release)
            {
                val = (1. - self->current_time * irel) * self->top_value;
            }
            else
            {
                if (self->ended == 0)
                {
                    self->triggers[i] = 1.0;
                }

                val = 0.;
                self->ended = 1;
            }
        }

        self->base.data[i] = self->current_val = val;
        self->current_time += self->sample_to_sec;
    }

    if (self->exp != 1.0)
    {
        for (i = 0; i < self->base.bufsize; i++)
        {
            self->base.data[i] = ENVELOPE_POW(self->base.data[i], self->exp);
        }
    }
}

static void fader_callback(void *object)
{
    asig_fader_process(object);
}

static void fader_expire(void *object)
{
    asig_fader_stop(object);
}

asig_status asig_fader_init(asig_fader *self, double sample_rate, int frames, const asig_allocator *allocator)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, fader_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->triggers = selected.alloc(selected.context, (size_t)frames * sizeof(asig_sample));
    if (!self->triggers)
    {
        asig_fader_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->triggers, 0, (size_t)frames * sizeof(asig_sample));
    asig_stream_init(&self->completion, frames, self->triggers, NULL, NULL);
    self->base.stream.on_duration = fader_expire;
    self->attack = 0.01;
    self->release = 0.1;
    self->exp = 1;
    self->sample_to_sec = 1.0 / sample_rate;
    asig_fader_refresh_mode(self);

    return ASIG_OK;
}

asig_status asig_fader_init_from_server(asig_fader *self, const asig_server *server, const asig_allocator *allocator)
{
    return asig_fader_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_fader_destroy(asig_fader *self)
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

void asig_fader_process(asig_fader *self)
{
    self->kernel(self);
    self->base.postprocess(&self->base);
}

void asig_fader_refresh_mode(asig_fader *self)
{
    if (!self || !self->base.data)
    {
        return;
    }

    self->kernel = self->duration == 0 ? generate_wait : generate_auto;
}

void asig_fader_retrigger(asig_fader *self)
{
    if (!self || !self->base.data)
    {
        return;
    }

    self->fade_mode = 0;
    self->ended = 0;
    self->current_time = 0;
    self->offset = self->current_val;
    asig_fader_refresh_mode(self);
}

void asig_fader_play(asig_fader *self)
{
    if (!self || !self->base.data)
    {
        return;
    }

    asig_fader_retrigger(self);
    asig_object_play(&self->base);
}

void asig_fader_stop(asig_fader *self)
{
    if (!self || !self->base.data)
    {
        return;
    }

    if (self->duration == 0)
    {
        self->fade_mode = 1;
        self->current_time = 0;
    }
    else
    {
        asig_fader_abort(self);
    }
}

void asig_fader_abort(asig_fader *self)
{
    if (!self || !self->base.data)
    {
        return;
    }

    asig_object_stop(&self->base);
    memset(self->triggers, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
}

const asig_stream *asig_fader_get_trigger(const asig_fader *self)
{
    return self && self->triggers ? &self->completion : NULL;
}

asig_status asig_fader_set_fadein(asig_fader *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->attack = value;

    return ASIG_OK;
}

asig_status asig_fader_set_fadeout(asig_fader *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->release = value;

    return ASIG_OK;
}

asig_status asig_fader_set_dur(asig_fader *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->duration = value;

    return ASIG_OK;
}

asig_status asig_fader_set_exp(asig_fader *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_sample narrowed = value;
    if (narrowed > 0)
    {
        self->exp = narrowed;
    }

    return ASIG_OK;
}
