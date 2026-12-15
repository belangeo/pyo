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

#include "score.h"

#include <math.h>
#include <string.h>
#include <limits.h>

static void process_callback(void *object)
{
    asig_score_process(object);
}

asig_status asig_score_init(
    asig_score *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    asig_score_callback callback,
    void *object,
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

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->callback = callback;
    self->object = object;
    self->input = input;
    self->last_value = -99;

    return ASIG_OK;
}

asig_status asig_score_init_from_server(
    asig_score *self,
    const asig_server *server,
    const asig_stream *input,
    asig_score_callback callback,
    void *object,
    const asig_allocator *allocator
)
{
    return asig_score_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        callback,
        object,
        allocator
    );
}

asig_status asig_score_process(asig_score *self)
{
    if (!self || !self->base.data || self->processing || self->destroy_pending)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->processing = 1;
    const asig_sample *input = self->input->data;
    for (int i = 0; i < self->base.bufsize && !self->destroy_pending; i++)
    {
        double converted = trunc((double)input[i]);
        if (!isfinite(converted) || converted < INT_MIN || converted > INT_MAX)
        {
            continue;
        }

        int value = (int)converted;
        if (value != self->last_value)
        {
            if (self->callback)
            {
                self->callback(self->object, value, i);
            }

            self->last_value = value;
        }
    }

    self->processing = 0;
    if (self->destroy_pending)
    {
        asig_score_destroy(self);
    }

    return ASIG_OK;
}

asig_status asig_score_set_callback(asig_score *self, asig_score_callback callback, void *object)
{
    if (!self || !self->base.data || self->destroy_pending)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->callback = callback;
    self->object = object;

    return ASIG_OK;
}

void asig_score_destroy(asig_score *self)
{
    if (!self)
    {
        return;
    }

    if (self->processing)
    {
        self->destroy_pending = 1;
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_score_set_input(asig_score *self, const asig_stream *input)
{
    if (!self || !self->base.data || self->destroy_pending || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}
