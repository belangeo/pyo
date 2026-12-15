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

#include "hilbert.h"

#include <math.h>
#include <string.h>

/* Poles for the two six-stage allpass branches. */
static const asig_sample poles[12] = {
    .3609, 2.7412, 11.1573, 44.7581, 179.6242, 798.4578,
    1.2524, 5.5671, 22.3423, 89.6271, 364.7914, 2770.1114
};

/* Compute allpass coefficients at sample precision, retaining separate conversion points. */
static int compute_coefficients(asig_hilbert *self)
{
    asig_sample polefreq[12], rc[12], alpha[12];
    for (int i = 0; i < 12; i++)
    {
        polefreq[i] = poles[i] * 15.0;
        rc[i] = 1.0 / (6.283185307179586476925286766559 * polefreq[i]);
        alpha[i] = 1.0 / rc[i];
        self->coefs[i] = -(1.0 - (alpha[i] / (2.0 * self->base.sr))) /
            (1.0 + (alpha[i] / (2.0 * self->base.sr)));
        if (!isfinite(self->coefs[i]))
        {
            return 0;
        }
    }

    return 1;
}

static void process_callback(void *object)
{
    asig_hilbert_process(object);
}

asig_status asig_hilbert_init(
    asig_hilbert *self,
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
    if (!asig_stream_is_valid(input, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_multi_output_init(
        &self->base,
        sample_rate,
        frames,
        2,
        &selected,
        process_callback,
        self
    );
    if (status != ASIG_OK)
    {
        return status;
    }

    if (!compute_coefficients(self))
    {
        asig_hilbert_destroy(self);

        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_hilbert_init_from_server(
    asig_hilbert *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_hilbert_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_hilbert_process(asig_hilbert *self)
{
    const asig_sample *input = self->input->data;
    asig_sample *real = self->base.samples;
    asig_sample *imag = real + self->base.bufsize;
    for (int i = 0; i < self->base.bufsize; i++)
    {
        asig_sample xn1 = input[i], yn1 = 0;
        for (int j = 0; j < 6; j++)
        {
            yn1 = self->coefs[j] * (xn1 - self->y1[j]) + self->x1[j];
            self->x1[j] = xn1;
            self->y1[j] = yn1;
            xn1 = yn1;
        }

        asig_sample xn2 = input[i], yn2 = 0;
        for (int j = 6; j < 12; j++)
        {
            yn2 = self->coefs[j] * (xn2 - self->y1[j]) + self->x1[j];
            self->x1[j] = xn2;
            self->y1[j] = yn2;
            xn2 = yn2;
        }

        real[i] = yn1;
        imag[i] = yn2;
    }
}

asig_status asig_hilbert_set_input(asig_hilbert *self, const asig_stream *input)
{
    if (!self || !self->base.samples || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

void asig_hilbert_destroy(asig_hilbert *self)
{
    if (!self)
    {
        return;
    }

    asig_multi_output_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}
