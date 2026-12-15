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

#include "osc_send.h"
#include "osc_network_internal.h"

static void process_callback(void *object)
{
    asig_osc_send_process(object);
}

asig_status asig_osc_send_init(
    asig_osc_send *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const char *host,
    int port,
    const char *path,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    self->allocator = selected;
    if (!asig_allocator_is_valid(&selected) || !asig_sample_rate_is_valid(sample_rate) || frames <= 0 ||
        !asig_stream_is_valid(input, frames) || port < 1 || port > 65535 || !osc_valid_path(path))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->path = osc_copy_string(&selected, path);
    self->host = host ? osc_copy_string(&selected, host) : NULL;
    if (!self->path || (host && !self->host))
    {
        asig_osc_send_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    char service[6];
    snprintf(service, sizeof(service), "%d", port);
    self->handle = lo_address_new(host, service);
    if (!self->handle)
    {
        asig_osc_send_destroy(self);

        return ASIG_IO_ERROR;
    }

    self->input = input;
    self->port = port;
    self->sr = sample_rate;
    self->bufsize = frames;
    self->buffer_rate = 1;
    asig_stream_init(&self->stream, frames, NULL, process_callback, self);

    return ASIG_OK;
}

asig_status asig_osc_send_init_from_server(
    asig_osc_send *self,
    const asig_server *server,
    const asig_stream *input,
    const char *host,
    int port,
    const char *path,
    const asig_allocator *allocator
)
{
    return asig_osc_send_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        host,
        port,
        path,
        allocator
    );
}

asig_status asig_osc_send_process(asig_osc_send *self)
{
    if (!self || !self->handle)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->last_status = ASIG_OK;
    self->count++;
    if (self->count >= self->buffer_rate)
    {
        self->count = 0;
        float value = (float)self->input->data[0];
        if (lo_send(self->handle, self->path, "f", value) < 0)
        {
            self->last_status = ASIG_IO_ERROR;
        }
    }

    return self->last_status;
}

asig_status asig_osc_send_set_input(asig_osc_send *self, const asig_stream *input)
{
    if (!self || !self->handle || !asig_stream_is_valid(input, self->bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_osc_send_set_buffer_rate(asig_osc_send *self, int blocks)
{
    if (!self || !self->handle || blocks < 1)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->buffer_rate = blocks;

    return ASIG_OK;
}

void asig_osc_send_destroy(asig_osc_send *self)
{
    if (!self)
    {
        return;
    }

    if (self->stream.server)
    {
        asig_server_remove(self->stream.server, &self->stream);
    }

    if (self->handle)
    {
        lo_address_free(self->handle);
    }

    if (self->path)
    {
        self->allocator.free(self->allocator.context, self->path);
    }

    if (self->host)
    {
        self->allocator.free(self->allocator.context, self->host);
    }

    memset(self, 0, sizeof(*self));
}
