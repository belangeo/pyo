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

#include "db_to_a.h"
#include "utils_internal.h"

/* Render DBToA using the selected numerical control mode. */
static void kernel_process(asig_db_to_a *self)
{
    int i;
    asig_sample db;
    const asig_sample *in = self->input_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        db = in[i];

        if (db <= -120.0)
        {
            self->base.data[i] = self->current_amp = 0.0;
            self->last_db = -120.0;
        }
        else if (db != self->last_db)
        {
            self->base.data[i] = self->current_amp = UTILS_POW(10.0, db * 0.05);
            self->last_db = db;
        }
        else
        {
            self->base.data[i] = self->current_amp;
        }
    }
}

/* Cache dispatch after a control or connection changes. */
static void select_process(asig_db_to_a *self)
{
    self->process = kernel_process;
}

/* Native scheduler owner; no Python state enters the numerical object. */
static void process_callback(void *object)
{
    asig_db_to_a_process(object);
}

asig_status asig_db_to_a_init(asig_db_to_a *self, double sample_rate, int frames, const asig_allocator *allocator)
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

    self->last_db = -120;
    self->current_amp = UTILS_POW(10.0, self->last_db * .05);
    select_process(self);

    return ASIG_OK;
}

asig_status asig_db_to_a_init_from_server(
    asig_db_to_a *self,
    const asig_server *server,
    const asig_allocator *allocator
)
{
    return asig_db_to_a_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_db_to_a_process(asig_db_to_a *self)
{
    if (!self->input_stream)
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
        return;
    }

    self->process(self);
    self->base.postprocess(&self->base);
}

void asig_db_to_a_destroy(asig_db_to_a *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_db_to_a_set_input(asig_db_to_a *self, double value, const asig_stream *source)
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
