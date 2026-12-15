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

#include "car_to_pol.h"

#include <math.h>
#include <string.h>

/* Keep coordinate conversion at the build-selected sample precision. */
#ifdef ASIG_USE_DOUBLE
#define SPECTRAL_SQRT sqrt
#define SPECTRAL_ATAN2 atan2
#else
#define SPECTRAL_SQRT sqrtf
#define SPECTRAL_ATAN2 atan2f
#endif // ASIG_USE_DOUBLE

static void car_to_pol_callback(void *object)
{
    asig_car_to_pol_process(object);
}

asig_status asig_car_to_pol_init(
    asig_car_to_pol *self,
    double sample_rate,
    int frames,
    const asig_stream *real,
    const asig_stream *imag,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    /* Preserve callbacks stored inside self before clearing it. */
    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_allocator_is_valid(&selected) || !asig_stream_is_valid(real, frames) ||
        !asig_stream_is_valid(imag, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_multi_output_init(
        &self->base,
        sample_rate,
        frames,
        2,
        &selected,
        car_to_pol_callback,
        self
    );
    if (status == ASIG_OK)
    {
        self->real = real;
        self->imag = imag;
    }

    return status;
}

asig_status asig_car_to_pol_init_from_server(
    asig_car_to_pol *self,
    const asig_server *server,
    const asig_stream *real,
    const asig_stream *imag,
    const asig_allocator *allocator
)
{
    return asig_car_to_pol_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        real,
        imag,
        allocator
    );
}

void asig_car_to_pol_process(asig_car_to_pol *self)
{
    const asig_sample *first = self->real->data;
    const asig_sample *second = self->imag->data;
    asig_sample *first_output = self->base.outputs[0].data;
    asig_sample *second_output = self->base.outputs[1].data;

    for (int i = 0; i < self->base.bufsize; i++)
    {
        first_output[i] = SPECTRAL_SQRT(first[i] * first[i] + second[i] * second[i]);
        second_output[i] = SPECTRAL_ATAN2(second[i], first[i]);
    }
}

const asig_stream *asig_car_to_pol_get_output(const asig_car_to_pol *self, asig_car_to_pol_output output)
{
    return self ? asig_multi_output_get_output(&self->base, (size_t)output) : NULL;
}

asig_status asig_car_to_pol_set_inputs(asig_car_to_pol *self, const asig_stream *real, const asig_stream *imag)
{
    if (!self || !asig_stream_is_valid(real, self->base.bufsize) ||
        !asig_stream_is_valid(imag, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->real = real;
    self->imag = imag;

    return ASIG_OK;
}

void asig_car_to_pol_destroy(asig_car_to_pol *self)
{
    if (!self)
    {
        return;
    }

    asig_multi_output_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}
