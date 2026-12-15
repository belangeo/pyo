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

#include "osc_receiver.h"

#include <lo/lo.h>
#include <stdio.h>
#include <string.h>

/* Owned address node; growth does not invalidate other records. */
struct asig_osc_address
{
    struct asig_osc_address *next;
    double value;
    char path[];
};

static int valid_path(const char *path)
{
    return path && path[0] == '/';
}

static struct asig_osc_address *find_address(const asig_osc_receiver *self, const char *path)
{
    for (struct asig_osc_address *entry = self->addresses; entry; entry = entry->next)
    {
        if (strcmp(entry->path, path) == 0)
        {
            return entry;
        }
    }

    return NULL;
}

asig_status asig_osc_receiver_set_value(asig_osc_receiver *self, const char *path, double value)
{
    if (!self || !self->handle || !valid_path(path))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    struct asig_osc_address *entry = find_address(self, path);
    if (!entry)
    {
        size_t length = strlen(path);
        if (length > SIZE_MAX - sizeof(*entry) - 1)
        {
            return ASIG_INVALID_ARGUMENT;
        }

        entry = self->allocator.alloc(self->allocator.context, sizeof(*entry) + length + 1);
        if (!entry)
        {
            return ASIG_OUT_OF_MEMORY;
        }

        memcpy(entry->path, path, length + 1);
        entry->next = self->addresses;
        self->addresses = entry;
    }

    entry->value = value;

    return ASIG_OK;
}

asig_status asig_osc_receiver_add_address(asig_osc_receiver *self, const char *path)
{
    return asig_osc_receiver_set_value(self, path, 0);
}

asig_status asig_osc_receiver_del_address(asig_osc_receiver *self, const char *path)
{
    if (!self || !valid_path(path))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    struct asig_osc_address **link = &self->addresses;
    while (*link && strcmp((*link)->path, path) != 0)
    {
        link = &(*link)->next;
    }

    if (!*link)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    struct asig_osc_address *entry = *link;
    *link = entry->next;
    self->allocator.free(self->allocator.context, entry);

    return ASIG_OK;
}

asig_status asig_osc_receiver_get_value(const asig_osc_receiver *self, const char *path, double *value)
{
    if (!self || !valid_path(path) || !value)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    struct asig_osc_address *entry = find_address(self, path);
    if (!entry)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    *value = entry->value;

    return ASIG_OK;
}

static int receive_value(
    const char *path,
    const char *types,
    lo_arg **args,
    int argc,
    lo_message message,
    void *object
)
{
    asig_osc_receiver *self = object;
    (void)types;
    (void)message;
    if (argc != 1)
    {
        return 1;
    }

    /* liblo argument storage need not be aligned for a native double access. */
    asig_sample value;
    memcpy(&value, args[0], sizeof(value));
    asig_status status = asig_osc_receiver_set_value(self, path, (double)value);
    if (status != ASIG_OK)
    {
        self->last_status = status;
    }

    return 0;
}

static void receiver_callback(void *object)
{
    asig_osc_receiver_process(object);
}

asig_status asig_osc_receiver_init(
    asig_osc_receiver *self,
    double sample_rate,
    int frames,
    int port,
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
    if (!asig_allocator_is_valid(&self->allocator) || !asig_sample_rate_is_valid(sample_rate) ||
        frames <= 0 || port < 0 || port > 65535)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    char service[6];
    snprintf(service, sizeof(service), "%d", port);
    self->handle = lo_server_new(port ? service : NULL, NULL);
    if (!self->handle)
    {
        return ASIG_IO_ERROR;
    }

/* liblo coerces numeric messages to the selected sample representation. */
#ifdef ASIG_USE_DOUBLE
    const char *type = "d";
#else
    const char *type = "f";
#endif // ASIG_USE_DOUBLE
    if (!lo_server_add_method(self->handle, NULL, type, receive_value, self))
    {
        asig_osc_receiver_destroy(self);
        return ASIG_OUT_OF_MEMORY;
    }

    self->sr = sample_rate;
    self->bufsize = frames;
    asig_stream_init(&self->stream, frames, NULL, receiver_callback, self);

    return ASIG_OK;
}

asig_status asig_osc_receiver_init_from_server(
    asig_osc_receiver *self,
    const asig_server *server,
    int port,
    const asig_allocator *allocator
)
{
    return asig_osc_receiver_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        port,
        allocator
    );
}

void asig_osc_receiver_destroy(asig_osc_receiver *self)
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
        lo_server_free(self->handle);
    }

    while (self->addresses)
    {
        struct asig_osc_address *entry = self->addresses;
        self->addresses = entry->next;
        self->allocator.free(self->allocator.context, entry);
    }

    memset(self, 0, sizeof(*self));
}

asig_status asig_osc_receiver_process(asig_osc_receiver *self)
{
    if (!self || !self->handle)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->last_status = ASIG_OK;
    int received;
    do
    {
        received = lo_server_recv_noblock(self->handle, 0);
    }
    while (received > 0);
    if (received < 0)
    {
        self->last_status = ASIG_IO_ERROR;
    }

    return self->last_status;
}

int asig_osc_receiver_get_port(asig_osc_receiver *self)
{
    return self && self->handle ? lo_server_get_port(self->handle) : 0;
}
