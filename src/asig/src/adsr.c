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

#include "adsr.h"

#include <math.h>
#include <string.h>

/* Preserve original sample-precision exponentiation. */
#ifdef ASIG_USE_DOUBLE
#define ENVELOPE_POW pow
#else
#define ENVELOPE_POW powf
#endif // ASIG_USE_DOUBLE

static void generate_auto(asig_adsr *self)
{
    asig_sample val, invatt, invdec, invrel;
    int i;

    if (self->current_time > self->duration)
    {
        asig_adsr_abort(self);
    }

    invatt = 1.0 / self->attack;
    invdec = 1.0 / self->decay;
    invrel = 1.0 / self->release;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->triggers[i] = 0.0;

        if (self->current_time <= self->attack)
        {
            val = self->current_time * invatt * (1.0 - self->offset) + self->offset;
        }
        else if (self->current_time <= (self->attack + self->decay))
        {
            val = (self->decay - (self->current_time - self->attack)) * invdec * (1. - self->sustain) + self->sustain;
        }
        else if (self->current_time > self->duration)
        {
            if (self->ended == 0)
            {
                self->triggers[i] = 1.0;
            }

            self->ended = 1;
            val = 0.;
        }
        else if (self->current_time >= (self->duration - self->release))
        {
            val = (self->duration - self->current_time) * invrel * self->sustain;
        }
        else
        {
            val = self->sustain;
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

static void generate_wait(asig_adsr *self)
{
    asig_sample val, invatt, invdec, invrel;
    int i;

    if (self->fade_mode == 1 && self->current_time > self->release)
    {
        asig_adsr_abort(self);
    }

    invatt = 1.0 / self->attack;
    invdec = 1.0 / self->decay;
    invrel = 1.0 / self->release;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->triggers[i] = 0.0;

        if (self->fade_mode == 0)
        {
            if (self->current_time <= self->attack)
            {
                val = self->current_time * invatt * (1.0 - self->offset) + self->offset;
            }
            else if (self->current_time <= (self->attack + self->decay))
            {
                val = (self->decay - (self->current_time - self->attack)) * invdec *
                    (1. - self->sustain) + self->sustain;
            }
            else
            {
                val = self->sustain;
            }

            self->top_value = val;
        }
        else
        {
            if (self->current_time <= self->release)
            {
                val = self->top_value * (1. - self->current_time * invrel);
            }
            else
            {
                if (self->ended == 0)
                {
                    self->triggers[i] = 1.0;
                }

                self->ended = 1;
                val = 0.;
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

static void adsr_callback(void *object)
{
    asig_adsr_process(object);
}

static void adsr_expire(void *object)
{
    asig_adsr_stop(object);
}

asig_status asig_adsr_init(asig_adsr *self, double sample_rate, int frames, const asig_allocator *allocator)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, adsr_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->triggers = selected.alloc(selected.context, (size_t)frames * sizeof(asig_sample));
    if (!self->triggers)
    {
        asig_adsr_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->triggers, 0, (size_t)frames * sizeof(asig_sample));
    asig_stream_init(&self->completion, frames, self->triggers, NULL, NULL);
    self->base.stream.on_duration = adsr_expire;
    self->attack = 0.01;
    self->release = 0.1;
    self->exp = 1;
    self->sample_to_sec = 1.0 / sample_rate;
    self->decay = 0.05;
    self->sustain = 0.707;
    asig_adsr_refresh_mode(self);

    return ASIG_OK;
}

asig_status asig_adsr_init_from_server(asig_adsr *self, const asig_server *server, const asig_allocator *allocator)
{
    return asig_adsr_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_adsr_destroy(asig_adsr *self)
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

void asig_adsr_process(asig_adsr *self)
{
    self->kernel(self);
    self->base.postprocess(&self->base);
}

void asig_adsr_refresh_mode(asig_adsr *self)
{
    if (!self || !self->base.data)
    {
        return;
    }

    self->kernel = self->duration == 0 ? generate_wait : generate_auto;
}

void asig_adsr_retrigger(asig_adsr *self)
{
    if (!self || !self->base.data)
    {
        return;
    }

    self->fade_mode = 0;
    self->ended = 0;
    self->current_time = 0;
    self->offset = self->current_val;
    asig_adsr_refresh_mode(self);
}

void asig_adsr_play(asig_adsr *self)
{
    if (!self || !self->base.data)
    {
        return;
    }

    asig_adsr_retrigger(self);
    asig_object_play(&self->base);
}

void asig_adsr_stop(asig_adsr *self)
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
        asig_adsr_abort(self);
    }
}

void asig_adsr_abort(asig_adsr *self)
{
    if (!self || !self->base.data)
    {
        return;
    }

    asig_object_stop(&self->base);
    memset(self->triggers, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
}

const asig_stream *asig_adsr_get_trigger(const asig_adsr *self)
{
    return self && self->triggers ? &self->completion : NULL;
}

asig_status asig_adsr_set_attack(asig_adsr *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->attack = value;
    if (self->attack < 0.000001)
    {
        self->attack = 0.000001;
    }

    return ASIG_OK;
}

asig_status asig_adsr_set_decay(asig_adsr *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->decay = value;
    if (self->decay < 0.000001)
    {
        self->decay = 0.000001;
    }

    return ASIG_OK;
}

asig_status asig_adsr_set_sustain(asig_adsr *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->sustain = value;
    if (self->sustain < 0)
    {
        self->sustain = 0;
    }
    else if (self->sustain > 1)
    {
        self->sustain = 1;
    }

    return ASIG_OK;
}

asig_status asig_adsr_set_release(asig_adsr *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->release = value;
    if (self->release < 0.000001)
    {
        self->release = 0.000001;
    }

    return ASIG_OK;
}

asig_status asig_adsr_set_dur(asig_adsr *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->duration = value;

    return ASIG_OK;
}

asig_status asig_adsr_set_exp(asig_adsr *self, double value)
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
