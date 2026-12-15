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

#include "yin.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Match the original sample-precision math operations. */
#ifdef ASIG_USE_DOUBLE
#define YIN_EXP exp
#else
#define YIN_EXP expf
#endif // ASIG_USE_DOUBLE

static void yin_callback(void *object)
{
    asig_yin_process(object);
}

asig_status asig_yin_init(
    asig_yin *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int winsize,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_allocator_is_valid(&selected) || !asig_stream_is_valid(input, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (winsize < 2 || winsize == INT_MAX || (size_t)winsize + 1 > SIZE_MAX / sizeof(asig_sample))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    winsize += winsize % 2;

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, yin_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input = input;
    self->winsize = winsize;
    self->halfsize = winsize / 2;
    self->tolerance = 0.15;
    self->minfreq = 40;
    self->maxfreq = 1000;
    self->cutoff = 1000;
    self->last_cutoff = -1;
    self->input_buffer = selected.alloc(selected.context, (size_t)winsize * sizeof(asig_sample));
    self->yin_buffer = selected.alloc(selected.context, (size_t)self->halfsize * sizeof(asig_sample));
    if (!self->input_buffer || !self->yin_buffer)
    {
        asig_yin_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->input_buffer, 0, (size_t)winsize * sizeof(asig_sample));
    memset(self->yin_buffer, 0, (size_t)self->halfsize * sizeof(asig_sample));

    return ASIG_OK;
}

asig_status asig_yin_init_from_server(
    asig_yin *self,
    const asig_server *server,
    const asig_stream *input,
    int winsize,
    const asig_allocator *allocator
)
{
    return asig_yin_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        winsize,
        allocator
    );
}

void asig_yin_destroy(asig_yin *self)
{
    if (!self)
    {
        return;
    }

    asig_allocator allocator = self->base.allocator;
    if (self->input_buffer)
    {
        allocator.free(allocator.context, self->input_buffer);
    }

    if (self->yin_buffer)
    {
        allocator.free(allocator.context, self->yin_buffer);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_yin_set_input(asig_yin *self, const asig_stream *input)
{
    if (!self || !asig_stream_is_valid(input, self->base.bufsize) || input->data == self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_yin_set_tolerance(asig_yin *self, double value)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->tolerance = (asig_sample)value;

    return ASIG_OK;
}

asig_status asig_yin_set_minfreq(asig_yin *self, double value)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->minfreq = (asig_sample)value;

    return ASIG_OK;
}

asig_status asig_yin_set_maxfreq(asig_yin *self, double value)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->maxfreq = (asig_sample)value;

    return ASIG_OK;
}

asig_status asig_yin_set_cutoff(asig_yin *self, double value)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->cutoff = (asig_sample)value;

    return ASIG_OK;
}

static int min_elem_pos(asig_sample *buf, int size)
{
    int i;
    int pos = 0;

    for (i = 1; i < size; i++)
    {
        if (buf[i] < buf[pos])
        {
            pos = i;
        }
    }

    return pos;
}

static asig_sample quadratic_interpolation(asig_sample *buf, int period, int size)
{
    int x0, x2;
    asig_sample pitch, s0, s1, s2;
    x0 = period < 1 ? period : period - 1;
    x2 = period + 1 < size ? period + 1 : period;

    if (x0 == period)
    {
        pitch = buf[period] <= buf[x2] ? period : x2;
    }
    else if (x2 == period)
    {
        pitch = buf[period] <= buf[x0] ? period : x0;
    }
    else
    {
        s0 = buf[x0];
        s1 = buf[period];
        s2 = buf[x2];
        pitch = period + 0.5 * (s2 - s0) / (s2 - 2.0 * s1 + s0);
    }

    return pitch;
}

void asig_yin_process(asig_yin *self)
{
    int i, j, period, tau = 0;
    asig_sample candidate, tmp = 0.0, tmp2 = 0.0;
    const asig_sample *in = self->input->data;

    if (self->cutoff != self->last_cutoff)
    {
        if (self->cutoff <= 1.0)
        {
            self->cutoff = 1.0;
        }
        else if (self->cutoff >= self->base.sr * 0.5)
        {
            self->cutoff = self->base.sr * 0.5;
        }

        self->last_cutoff = self->cutoff;
        self->c2 = YIN_EXP(-6.283185307179586476925286766559 * self->cutoff / self->base.sr);
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->y1 = in[i] + (self->y1 - in[i]) * self->c2;
        self->input_buffer[self->input_count] = self->y1;

        if (++self->input_count == self->winsize)
        {
            self->input_count = 0;

            self->yin_buffer[0] = 1.0;

            for (tau = 1; tau < self->halfsize; tau++)
            {
                self->yin_buffer[tau] = 0.0;

                for (j = 0; j < self->halfsize; j++)
                {
                    tmp = self->input_buffer[j] - self->input_buffer[j + tau];
                    self->yin_buffer[tau] += tmp * tmp;
                }

                tmp2 += self->yin_buffer[tau];
                self->yin_buffer[tau] *= tau / tmp2;
                period = tau - 3;

                if (tau > 4 && (self->yin_buffer[period] < self->tolerance) &&
                    (self->yin_buffer[period] < self->yin_buffer[period + 1]))
                {
                    candidate = quadratic_interpolation(self->yin_buffer, period, self->halfsize);
                    goto founded;
                }
            }

            candidate = quadratic_interpolation(
                self->yin_buffer,
                min_elem_pos(self->yin_buffer, self->halfsize),
                self->halfsize
            );

founded:

            candidate = self->base.sr / candidate;

            if (candidate > self->minfreq && candidate < self->maxfreq)
            {
                self->pitch = candidate;
            }

        }

        self->base.data[i] = self->pitch;
    }

    self->base.postprocess(&self->base);
}
