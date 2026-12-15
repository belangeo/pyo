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

#include "pink_noise.h"

#include <string.h>

static void process_callback(void *object)
{
    asig_pink_noise_process(object);
}

asig_status asig_pink_noise_init(
    asig_pink_noise *self,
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

    return ASIG_OK;
}

asig_status asig_pink_noise_init_from_server(
    asig_pink_noise *self,
    const asig_server *server,
    uint32_t *random_state,
    const asig_allocator *allocator
)
{
    return asig_pink_noise_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        random_state,
        allocator
    );
}

void asig_pink_noise_process(asig_pink_noise *self)
{
    for (int i = 0; i < self->base.bufsize; i++)
    {
        asig_sample input = asig_random_uniform(self->random_state) * 1.98 - 0.99;
        self->c0 = self->c0 * 0.99886 + input * 0.0555179;
        self->c1 = self->c1 * 0.99332 + input * 0.0750759;
        self->c2 = self->c2 * 0.96900 + input * 0.1538520;
        self->c3 = self->c3 * 0.86650 + input * 0.3104856;
        self->c4 = self->c4 * 0.55000 + input * 0.5329522;
        self->c5 = self->c5 * -0.7616 - input * 0.0168980;
        asig_sample value = self->c0 + self->c1 + self->c2 + self->c3 + self->c4 + self->c5 + self->c6 + input * 0.5362;
        self->base.data[i] = value * 0.2;
        self->c6 = input * 0.115926;
    }

    self->base.postprocess(&self->base);
}

asig_status asig_pink_noise_set_random_state(asig_pink_noise *self, uint32_t *random_state)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->random_state = random_state;

    return ASIG_OK;
}

void asig_pink_noise_destroy(asig_pink_noise *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}
