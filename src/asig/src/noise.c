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

#include "noise.h"

#include <string.h>

/* Shared uniform generation preserves sample conversion before double scaling. */
static void generate_uniform(asig_noise *self)
{
    for (int i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = asig_random_uniform(self->random_state) * 1.98 - 0.99;
    }
}

/* Unsigned recurrence defines the legacy low-16-bit sequence without signed overflow. */
static void generate_cheap(asig_noise *self)
{
    for (int i = 0; i < self->base.bufsize; i++)
    {
        self->seed = (self->seed * UINT32_C(15625) + 1) & UINT32_C(0xFFFF);
        self->base.data[i] = ((int)self->seed - 0x8000) * 3.0517578125e-05;
    }
}

static void process_callback(void *object)
{
    asig_noise_process(object);
}

asig_status asig_noise_init(
    asig_noise *self,
    double sample_rate,
    int frames,
    uint32_t *random_state,
    uint32_t seed,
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
    self->seed = seed;
    self->process = generate_uniform;

    return ASIG_OK;
}

asig_status asig_noise_init_from_server(
    asig_noise *self,
    const asig_server *server,
    uint32_t *random_state,
    uint32_t seed,
    const asig_allocator *allocator
)
{
    return asig_noise_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        random_state,
        seed,
        allocator
    );
}

void asig_noise_process(asig_noise *self)
{
    self->process(self);

    self->base.postprocess(&self->base);
}

asig_status asig_noise_set_random_state(asig_noise *self, uint32_t *random_state)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->random_state = random_state;

    return ASIG_OK;
}

void asig_noise_destroy(asig_noise *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_noise_set_type(asig_noise *self, int type)
{
    if (!self || !self->base.data || type < 0 || type > 1)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->type = type;
    self->process = type ? generate_cheap : generate_uniform;

    return ASIG_OK;
}

asig_status asig_noise_set_seed(asig_noise *self, uint32_t seed)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->seed = seed;

    return ASIG_OK;
}
