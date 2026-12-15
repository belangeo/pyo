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

#include "midi_del_adsr.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Preserve the original sample-precision power conversion. */
#ifdef ASIG_USE_DOUBLE
#define MIDI_POW pow
#else
#define MIDI_POW powf
#endif // ASIG_USE_DOUBLE

static void generate(asig_midi_del_adsr *self)
{
    asig_sample val;
    int i;

    const asig_sample *in = self->input_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (self->fade_mode == 0 && in[i] > 0.0)
        {
            self->fade_mode = 1;
            self->init_amp = in[i];
            self->exp_scale = MIDI_POW(self->init_amp, 1.0 / self->exp) / self->init_amp;
            self->offset_amp = self->buf[i];
            self->sustain_amp = self->init_amp * self->sustain;
            self->current_time = 0.0;
            self->inv_attack = 1.0 / self->attack;
            self->inv_decay = 1.0 / self->decay;
            self->delay_plus_attack = self->delay + self->attack;
            self->delay_plus_attack_plus_decay = self->delay + self->attack + self->decay;
            self->init_amp_minus_offset_amp = self->init_amp - self->offset_amp;
            self->init_amp_minus_sustain_amp = self->init_amp - self->sustain_amp;
        }
        else if (self->fade_mode == 1 && in[i] == 0.0)
        {
            self->fade_mode = 0;
            self->current_time = 0.0;
            self->inv_release = 1.0 / self->release;
        }

        if (self->fade_mode == 1)
        {
            if (self->current_time < self->delay)
            {
                val = 0.0;
            }

            else if (self->current_time <= self->delay_plus_attack)
            {
                val = (self->current_time - self->delay) * self->inv_attack * self->init_amp_minus_offset_amp + self->offset_amp;
            }

            else if (self->current_time <= self->delay_plus_attack_plus_decay)
            {
                val = (self->decay - (self->current_time - self->delay - self->attack)) * self->inv_decay * self->init_amp_minus_sustain_amp + self->sustain_amp;
            }

            else
            {
                val = self->sustain_amp;
            }

            self->top_value = val;
        }
        else
        {
            if (self->current_time <= self->release)
            {
                val = self->top_value * (1. - self->current_time * self->inv_release);
            }

            else
            {
                val = 0.;
            }

        }

        self->buf[i] = val;
        self->current_time += self->sample_to_sec;
    }

    if (self->exp != 1.0)
    {
        for (i = 0; i < self->base.bufsize; i++)
        {
            self->base.data[i] = MIDI_POW(self->buf[i] * self->exp_scale, self->exp);
        }
    }
    else
    {
        for (i = 0; i < self->base.bufsize; i++)
        {
            self->base.data[i] = self->buf[i];
        }
    }
}

void asig_midi_del_adsr_process(asig_midi_del_adsr *self)
{
    generate(self);
    self->base.postprocess(&self->base);
}

asig_status asig_midi_del_adsr_set_delay(asig_midi_del_adsr *self, asig_sample value)
{
    if (!self || !self->base.data || !(isfinite(value)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

        self->delay = value;
        self->delay_plus_attack = self->delay + self->attack;
        self->delay_plus_attack_plus_decay = self->delay + self->attack + self->decay;

    return ASIG_OK;
}

asig_status asig_midi_del_adsr_set_attack(asig_midi_del_adsr *self, asig_sample value)
{
    if (!self || !self->base.data || !(isfinite(value)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

        self->attack = value;

        if (self->attack < 0.000001)
        {
            self->attack = 0.000001;
        }

        self->inv_attack = 1.0 / self->attack;
        self->delay_plus_attack = self->delay + self->attack;
        self->delay_plus_attack_plus_decay = self->delay + self->attack + self->decay;

    return ASIG_OK;
}

asig_status asig_midi_del_adsr_set_decay(asig_midi_del_adsr *self, asig_sample value)
{
    if (!self || !self->base.data || !(isfinite(value)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

        self->decay = value;

        if (self->decay < 0.000001)
        {
            self->decay = 0.000001;
        }

        self->inv_decay = 1.0 / self->decay;
        self->delay_plus_attack_plus_decay = self->delay + self->attack + self->decay;

    return ASIG_OK;
}

asig_status asig_midi_del_adsr_set_sustain(asig_midi_del_adsr *self, asig_sample value)
{
    if (!self || !self->base.data || !(isfinite(value)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

        self->sustain = value;

        if (self->sustain < 0.0)
        {
            self->sustain = 0.0;
        }

        else if (self->sustain > 1.0)
        {
            self->sustain = 1.0;
        }

    return ASIG_OK;
}

asig_status asig_midi_del_adsr_set_release(asig_midi_del_adsr *self, asig_sample value)
{
    if (!self || !self->base.data || !(isfinite(value)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

        self->release = value;

        if (self->release < 0.000001)
        {
            self->release = 0.000001;
        }

        self->inv_release = 1.0 / self->release;

    return ASIG_OK;
}

asig_status asig_midi_del_adsr_set_exp(asig_midi_del_adsr *self, asig_sample value)
{
    if (!self || !self->base.data || !(isfinite(value) && value > 0))
    {
        return ASIG_INVALID_ARGUMENT;
    }

        asig_sample tmp = value;

        if (tmp > 0.0)
        {
            self->exp = tmp;
        }

    return ASIG_OK;
}

asig_status asig_midi_del_adsr_set_input(asig_midi_del_adsr *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input_stream = input;

    return ASIG_OK;
}

static void process_callback(void *object)
{
    asig_midi_del_adsr_process(object);
}

void asig_midi_del_adsr_destroy(asig_midi_del_adsr *self)
{
    if (!self)
    {
        return;
    }

    if (self->buf)
    {
        self->base.allocator.free(self->base.allocator.context, self->buf);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_midi_del_adsr_init(
    asig_midi_del_adsr *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    asig_sample delay,
    asig_sample attack,
    asig_sample decay,
    asig_sample sustain,
    asig_sample release,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_stream_is_valid(input, frames) ||
        !isfinite(delay) ||
        !isfinite(attack) ||
        !isfinite(decay) ||
        !isfinite(sustain) ||
        !isfinite(release))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input_stream = input;
    self->delay = delay;
    self->attack = attack;
    self->decay = decay;
    self->sustain = sustain;
    self->release = release;
    self->exp = self->exp_scale = 1;
    self->sample_to_sec = 1. / sample_rate;
    self->buf = selected.alloc(selected.context, (size_t)frames * sizeof(asig_sample));
    if (!self->buf)
    {
        asig_midi_del_adsr_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->buf, 0, (size_t)frames * sizeof(asig_sample));
    self->attack = attack < .000001 ? .000001 : attack;
    self->decay = decay < .000001 ? .000001 : decay;
    self->release = release < .000001 ? .000001 : release;
    self->sustain = sustain < 0 ? 0 : sustain > 1 ? 1 : sustain;

    return ASIG_OK;
}

asig_status asig_midi_del_adsr_init_from_server(
    asig_midi_del_adsr *self,
    const asig_server *server,
    const asig_stream *input,
    asig_sample delay,
    asig_sample attack,
    asig_sample decay,
    asig_sample sustain,
    asig_sample release,
    const asig_allocator *allocator
)
{
    return asig_midi_del_adsr_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        delay,
        attack,
        decay,
        sustain,
        release,
        allocator
    );
}
