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

#include "osc_list_receive.h"

#include <float.h>
#include <math.h>
#include <string.h>

static void receive_callback(void *object)
{
    asig_osc_list_receive_process(object);
}

asig_status asig_osc_list_receive_init(
    asig_osc_list_receive *self,
    double sample_rate,
    int frames,
    const asig_osc_list_receiver *receiver,
    const char *path,
    int component,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    double initial, factor = 1.0 / (0.01 * sample_rate);
    if (!receiver || receiver->sr != sample_rate || receiver->bufsize != frames ||
        asig_osc_list_receiver_get_value(receiver, path, component, &initial) != ASIG_OK ||
        !isfinite(factor) || factor > FLT_MAX)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, receive_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    size_t length = strlen(path) + 1;
    self->path = self->base.allocator.alloc(self->base.allocator.context, length);
    if (!self->path)
    {
        asig_osc_list_receive_destroy(self);
        return ASIG_OUT_OF_MEMORY;
    }

    memcpy(self->path, path, length);
    self->receiver = receiver;
    self->component = component;
    self->factor = (asig_sample)factor;
    self->interpolation = 1;

    return ASIG_OK;
}

asig_status asig_osc_list_receive_init_from_server(
    asig_osc_list_receive *self,
    const asig_server *server,
    const asig_osc_list_receiver *receiver,
    const char *path,
    int component,
    const asig_allocator *allocator
)
{
    return asig_osc_list_receive_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        receiver,
        path,
        component,
        allocator
    );
}

void asig_osc_list_receive_destroy(asig_osc_list_receive *self)
{
    if (!self)
    {
        return;
    }

    if (self->path)
    {
        self->base.allocator.free(self->base.allocator.context, self->path);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_osc_list_receive_process(asig_osc_list_receive *self)
{
    double latest = 0;

    asig_osc_list_receiver_get_value(self->receiver, self->path, self->component, &latest);
    asig_sample target = (asig_sample)latest;

    for (int i = 0; i < self->base.bufsize; i++)
    {
        if (self->interpolation == 1)
        {
            self->value = self->value + (target - self->value) * self->factor;
        }
        else
        {
            self->value = target;
        }

        self->base.data[i] = self->value;
    }

    self->base.postprocess(&self->base);
}

void asig_osc_list_receive_set_interpolation(asig_osc_list_receive *self, int enabled)
{
    self->interpolation = enabled;
}
