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

#include "brown_noise.h"

#include <math.h>
#include <string.h>

static void process_callback(void *object)
{
    asig_brown_noise_process(object);
}

asig_status asig_brown_noise_init(
    asig_brown_noise *self,
    double sample_rate,
    int frames,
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
    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->random_state = random_state;
#ifdef ASIG_USE_DOUBLE
    asig_sample b = 2.0 - cos((2 * 3.14159265358979323846) * 20.0 / sample_rate);
    self->coefficient = b - sqrt(b * b - 1.0);
#else
    asig_sample b = 2.0 - cosf((2 * 3.14159265358979323846) * 20.0 / sample_rate);
    self->coefficient = b - sqrtf(b * b - 1.0);
#endif // ASIG_USE_DOUBLE

    return ASIG_OK;
}

asig_status asig_brown_noise_init_from_server(
    asig_brown_noise *self,
    const asig_server *server,
    uint32_t *random_state,
    const asig_allocator *allocator
)
{
    return asig_brown_noise_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        random_state,
        allocator
    );
}

void asig_brown_noise_process(asig_brown_noise *self)
{
    for (int i = 0; i < self->base.bufsize; i++)
    {
        asig_sample random = asig_random_uniform(self->random_state) * 1.98 - 0.99;
        self->y1 = random + (self->y1 - random) * self->coefficient;
        self->base.data[i] = self->y1 * 20.0;
    }

    self->base.postprocess(&self->base);
}

asig_status asig_brown_noise_set_random_state(asig_brown_noise *self, uint32_t *random_state)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->random_state = random_state;

    return ASIG_OK;
}

void asig_brown_noise_destroy(asig_brown_noise *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}
