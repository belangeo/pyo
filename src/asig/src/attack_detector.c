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

#include "attack_detector.h"

#include <limits.h>
#include <math.h>
#include <string.h>

#ifdef ASIG_USE_DOUBLE
/* Preserve the legacy double-precision transcendental evaluation. */
#define attack_exp exp
#define attack_log10 log10
#else
/* Preserve the legacy sample narrowing before transcendental evaluation. */
#define attack_exp expf
#define attack_log10 log10f
#endif // ASIG_USE_DOUBLE

/* Match the legacy TWOPI expression. */
#define ATTACK_TWO_PI (2 * 3.14159265358979323846)

static void attack_callback(void *object)
{
    asig_attack_detector_process(object);
}

asig_status asig_attack_detector_init(
    asig_attack_detector *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    double history_length = 0.055 * sample_rate + 0.5;
    if (!asig_sample_rate_is_valid(sample_rate) || !isfinite(history_length) || history_length < 1 ||
        history_length >= INT_MAX || 0.1 * sample_rate + 0.5 >= (double)LONG_MAX ||
        !asig_stream_is_valid(input, frames) || frames <= 0 ||
        history_length + 1 > (double)(SIZE_MAX / sizeof(asig_sample)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, attack_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input = input;
    self->memsize = (int)history_length;
    self->buffer = selected.alloc(selected.context, ((size_t)self->memsize + 1) * sizeof(*self->buffer));
    if (!self->buffer)
    {
        asig_attack_detector_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->buffer, 0, ((size_t)self->memsize + 1) * sizeof(*self->buffer));
    self->followdb = -120;
    asig_attack_detector_set_deltime(self, (asig_sample)0.005);
    asig_attack_detector_set_cutoff(self, 10);
    asig_attack_detector_set_maxthresh(self, 3);
    asig_attack_detector_set_minthresh(self, -30);
    asig_attack_detector_set_reltime(self, (asig_sample)0.1);

    return ASIG_OK;
}

asig_status asig_attack_detector_init_from_server(
    asig_attack_detector *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_attack_detector_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_attack_detector_destroy(asig_attack_detector *self)
{
    if (!self)
    {
        return;
    }

    if (self->buffer)
    {
        self->base.allocator.free(self->base.allocator.context, self->buffer);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_attack_detector_set_input(asig_attack_detector *self, const asig_stream *input)
{
    if (!self || !asig_stream_is_valid(input, self->base.bufsize) || input->data == self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_attack_detector_set_deltime(asig_attack_detector *self, double value)
{
    asig_sample control = (asig_sample)value;
    if (!self || !isfinite(control))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (control < 0.001)
    {
        control = 0.001;
    }

    if (control > 0.05)
    {
        control = 0.05;
    }

    self->deltime = control;
    self->sampdel = (int)(self->deltime * self->base.sr);

    return ASIG_OK;
}

asig_status asig_attack_detector_set_cutoff(asig_attack_detector *self, double value)
{
    asig_sample control = (asig_sample)value;
    if (!self || !isfinite(control))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (control < 1.0)
    {
        control = 1.0;
    }

    if (control > 1000.0)
    {
        control = 1000.0;
    }

    self->cutoff = control;
    self->folfactor = attack_exp(-ATTACK_TWO_PI * self->cutoff / self->base.sr);

    return ASIG_OK;
}

asig_status asig_attack_detector_set_maxthresh(asig_attack_detector *self, double value)
{
    asig_sample control = (asig_sample)value;
    if (!self || !isfinite(control))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (control < 0.0)
    {
        control = 0.0;
    }

    if (control > 18.0)
    {
        control = 18.0;
    }

    self->maxthresh = control;

    return ASIG_OK;
}

asig_status asig_attack_detector_set_minthresh(asig_attack_detector *self, double value)
{
    asig_sample control = (asig_sample)value;
    if (!self || !isfinite(control))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (control < -90.0)
    {
        control = -90.0;
    }

    if (control > 0.0)
    {
        control = 0.0;
    }

    self->minthresh = control;

    return ASIG_OK;
}

asig_status asig_attack_detector_set_reltime(asig_attack_detector *self, double value)
{
    asig_sample control = (asig_sample)value;
    if (!self || !isfinite(control))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (control < 0.001)
    {
        control = 0.001;
    }

    if (control * self->base.sr + 0.5 >= (double)LONG_MAX)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->reltime = control;
    self->maxtime = (long)(self->reltime * self->base.sr + 0.5);

    return ASIG_OK;
}

void asig_attack_detector_ready(asig_attack_detector *self)
{
    self->overminok = 1;
    self->timer = self->maxtime;
}

void asig_attack_detector_process(asig_attack_detector *self)
{
    int i, ind;
    asig_sample absin;
    asig_sample *in = self->input->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = 0.0;
        absin = in[i];

        // envelope follower
        if (absin < 0.0)
        {
            absin = -absin;
        }

        self->follow = absin + self->folfactor * (self->follow - absin);

        // follower in dB
        if (self->follow <= 0.000001)
        {
            self->followdb = -120.0;
        }
        else
        {
            self->followdb = 20.0 * attack_log10(self->follow);
        }

        // previous analysis
        ind = self->incount - self->sampdel;

        if (ind < 0)
        {
            ind += self->memsize;
        }

        self->previous = self->buffer[ind];
        self->buffer[self->incount] = self->followdb;
        self->incount++;

        if (self->incount >= self->memsize)
        {
            self->incount = 0;
        }

        // if release time has past
        if (self->timer >= self->maxtime)
        {
            // if rms is over min threshold
            if (self->overminok)
            {
                // if rms is greater than previous + maxthresh
                if (self->followdb > (self->previous + self->maxthresh))
                {
                    self->base.data[i] = 1.0;
                    self->overminok = self->belowminok = 0;
                    self->timer = 0;
                }
            }
        }

        if (self->belowminok == 0 && self->followdb < self->minthresh)
        {
            self->belowminok = 1;
        }
        else if (self->belowminok == 1 && self->followdb > self->minthresh)
        {
            self->overminok = 1;
        }

        if (self->timer < LONG_MAX)
        {
            self->timer++;
        }
    }

    self->base.postprocess(&self->base);
}
