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

#include "a_to_db.h"
#include "utils_internal.h"

/* Render AToDB using the selected numerical control mode. */
static void kernel_process(asig_a_to_db *self)
{
    int i;
    asig_sample amp;
    const asig_sample *in = self->input_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        amp = in[i];

        if (amp <= 0.000001)
        {
            self->base.data[i] = self->current_db = -120.0;
            self->last_amp = 0.000001;
        }
        else if (amp != self->last_amp)
        {
            self->base.data[i] = self->current_db = 20.0 * UTILS_LOG10(amp);
            self->last_amp = amp;
        }
        else
        {
            self->base.data[i] = self->current_db;
        }
    }
}

/* Cache dispatch after a control or connection changes. */
static void select_process(asig_a_to_db *self)
{
    self->process = kernel_process;
}

/* Native scheduler owner; no Python state enters the numerical object. */
static void process_callback(void *object)
{
    asig_a_to_db_process(object);
}

asig_status asig_a_to_db_init(asig_a_to_db *self, double sample_rate, int frames, const asig_allocator *allocator)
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

    self->last_amp = .000001;
    self->current_db = 20.0 * UTILS_LOG10(self->last_amp);
    select_process(self);

    return ASIG_OK;
}

asig_status asig_a_to_db_init_from_server(
    asig_a_to_db *self,
    const asig_server *server,
    const asig_allocator *allocator
)
{
    return asig_a_to_db_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_a_to_db_process(asig_a_to_db *self)
{
    if (!self->input_stream)
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
        return;
    }

    self->process(self);
    self->base.postprocess(&self->base);
}

void asig_a_to_db_destroy(asig_a_to_db *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_a_to_db_set_input(asig_a_to_db *self, double value, const asig_stream *source)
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
