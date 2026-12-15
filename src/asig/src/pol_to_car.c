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

#include "pol_to_car.h"

#include <math.h>
#include <string.h>

/* Keep coordinate conversion at the build-selected sample precision. */
#ifdef ASIG_USE_DOUBLE
#define SPECTRAL_COS cos
#define SPECTRAL_SIN sin
#else
#define SPECTRAL_COS cosf
#define SPECTRAL_SIN sinf
#endif // ASIG_USE_DOUBLE

static void pol_to_car_callback(void *object)
{
    asig_pol_to_car_process(object);
}

asig_status asig_pol_to_car_init(
    asig_pol_to_car *self,
    double sample_rate,
    int frames,
    const asig_stream *mag,
    const asig_stream *angle,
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
    if (!asig_allocator_is_valid(&selected) || !asig_stream_is_valid(mag, frames) ||
        !asig_stream_is_valid(angle, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_multi_output_init(
        &self->base,
        sample_rate,
        frames,
        2,
        &selected,
        pol_to_car_callback,
        self
    );
    if (status == ASIG_OK)
    {
        self->mag = mag;
        self->angle = angle;
    }

    return status;
}

asig_status asig_pol_to_car_init_from_server(
    asig_pol_to_car *self,
    const asig_server *server,
    const asig_stream *mag,
    const asig_stream *angle,
    const asig_allocator *allocator
)
{
    return asig_pol_to_car_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        mag,
        angle,
        allocator
    );
}

void asig_pol_to_car_process(asig_pol_to_car *self)
{
    const asig_sample *first = self->mag->data;
    const asig_sample *second = self->angle->data;
    asig_sample *first_output = self->base.outputs[0].data;
    asig_sample *second_output = self->base.outputs[1].data;

    for (int i = 0; i < self->base.bufsize; i++)
    {
        first_output[i] = first[i] * SPECTRAL_COS(second[i]);
        second_output[i] = first[i] * SPECTRAL_SIN(second[i]);
    }
}

const asig_stream *asig_pol_to_car_get_output(const asig_pol_to_car *self, asig_pol_to_car_output output)
{
    return self ? asig_multi_output_get_output(&self->base, (size_t)output) : NULL;
}

asig_status asig_pol_to_car_set_inputs(asig_pol_to_car *self, const asig_stream *mag, const asig_stream *angle)
{
    if (!self || !asig_stream_is_valid(mag, self->base.bufsize) ||
        !asig_stream_is_valid(angle, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->mag = mag;
    self->angle = angle;

    return ASIG_OK;
}

void asig_pol_to_car_destroy(asig_pol_to_car *self)
{
    if (!self)
    {
        return;
    }

    asig_multi_output_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}
