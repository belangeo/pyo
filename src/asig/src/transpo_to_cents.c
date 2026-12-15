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

#include "transpo_to_cents.h"
#include "utils_internal.h"

/* Render TranspoToCents using the selected numerical control mode. */
static void kernel_process(asig_transpo_to_cents *self)
{
    int i;
    asig_sample transpo;
    const asig_sample *in = self->input_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        transpo = in[i];

        if (transpo != self->last_transpo)
        {
            self->base.data[i] = self->current_cents = 1200.0 * UTILS_LOG2(transpo);
            self->last_transpo = transpo;
        }
        else
        {
            self->base.data[i] = self->current_cents;
        }
    }
}

/* Cache dispatch after a control or connection changes. */
static void select_process(asig_transpo_to_cents *self)
{
    self->process = kernel_process;
}

/* Native scheduler owner; no Python state enters the numerical object. */
static void process_callback(void *object)
{
    asig_transpo_to_cents_process(object);
}

asig_status asig_transpo_to_cents_init(
    asig_transpo_to_cents *self,
    double sample_rate,
    int frames,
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

    self->last_transpo = 1;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_transpo_to_cents_init_from_server(
    asig_transpo_to_cents *self,
    const asig_server *server,
    const asig_allocator *allocator
)
{
    return asig_transpo_to_cents_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_transpo_to_cents_process(asig_transpo_to_cents *self)
{
    if (!self->input_stream)
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
        return;
    }

    self->process(self);
    self->base.postprocess(&self->base);
}

void asig_transpo_to_cents_destroy(asig_transpo_to_cents *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_transpo_to_cents_set_input(asig_transpo_to_cents *self, double value, const asig_stream *source)
{
    (void)value;
    if (!self || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input_stream = source;
    select_process(self);

    return ASIG_OK;
}
