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

#include "osc_data_send.h"
#include "osc_network_internal.h"

/* One owned stack node and optional retained host preparation owner. */
struct asig_osc_pending
{
    struct asig_osc_pending *next;
    asig_osc_message message;
    void *object;
    asig_osc_message_prepare prepare;
    asig_osc_owner_hook release;
};

static void process_callback(void *object)
{
    asig_osc_data_send_process(object);
}

static void release_entry(asig_osc_data_send *self, struct asig_osc_pending *entry)
{
    asig_osc_message_destroy(&entry->message);
    if (entry->release)
    {
        entry->release(entry->object);
    }

    self->allocator.free(self->allocator.context, entry);
}

asig_status asig_osc_data_send_init(
    asig_osc_data_send *self,
    double sample_rate,
    int frames,
    const char *types,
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
        !types || port < 1 || port > 65535 || !osc_valid_path(path))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (const char *tag = types; *tag; tag++)
    {
        if (!strchr("ihfdsbmcTFN", *tag))
        {
            return ASIG_INVALID_ARGUMENT;
        }
    }

    self->types = osc_copy_string(&selected, types);
    self->path = osc_copy_string(&selected, path);
    self->host = host ? osc_copy_string(&selected, host) : NULL;
    if (!self->types || !self->path || (host && !self->host))
    {
        asig_osc_data_send_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    char service[6];
    snprintf(service, sizeof(service), "%d", port);
    self->handle = lo_address_new(host, service);
    if (!self->handle)
    {
        asig_osc_data_send_destroy(self);

        return ASIG_IO_ERROR;
    }

    self->sr = sample_rate;
    self->bufsize = frames;
    asig_stream_init(&self->stream, frames, NULL, process_callback, self);

    return ASIG_OK;
}

asig_status asig_osc_data_send_init_from_server(
    asig_osc_data_send *self,
    const asig_server *server,
    const char *types,
    const char *host,
    int port,
    const char *path,
    const asig_allocator *allocator
)
{
    return asig_osc_data_send_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        types,
        host,
        port,
        path,
        allocator
    );
}

asig_status asig_osc_data_send_enqueue_values(asig_osc_data_send *self, const asig_osc_value *values, size_t count)
{
    if (!self || !self->handle || self->destroy_pending || strlen(self->types) != count || (count && !values))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (size_t i = 0; i < count; i++)
    {
        if ((int)values[i].type != self->types[i])
        {
            return ASIG_INVALID_ARGUMENT;
        }
    }

    struct asig_osc_pending *entry = self->allocator.alloc(self->allocator.context, sizeof(*entry));
    if (!entry)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memset(entry, 0, sizeof(*entry));
    asig_status status = asig_osc_message_init(&entry->message);
    if (status == ASIG_OK)
    {
        status = asig_osc_message_set(&entry->message, values, count);
    }

    if (status != ASIG_OK)
    {
        release_entry(self, entry);

        return status;
    }

    entry->next = self->pending;
    self->pending = entry;
    self->pending_count++;

    return ASIG_OK;
}

asig_status asig_osc_data_send_enqueue_deferred(
    asig_osc_data_send *self,
    void *object,
    asig_osc_message_prepare prepare,
    asig_osc_owner_hook retain,
    asig_osc_owner_hook release
)
{
    if (!self || !self->handle || self->destroy_pending || !prepare || (!retain != !release))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    struct asig_osc_pending *entry = self->allocator.alloc(self->allocator.context, sizeof(*entry));
    if (!entry)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memset(entry, 0, sizeof(*entry));
    asig_status status = asig_osc_message_init(&entry->message);
    if (status != ASIG_OK)
    {
        release_entry(self, entry);

        return status;
    }

    entry->object = object;
    entry->prepare = prepare;
    entry->release = release;
    if (retain)
    {
        retain(object);
    }

    entry->next = self->pending;
    self->pending = entry;
    self->pending_count++;

    return ASIG_OK;
}

asig_status asig_osc_data_send_process(asig_osc_data_send *self)
{
    if (!self || !self->handle || self->processing || self->destroy_pending)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->processing = 1;
    self->last_status = ASIG_OK;
    while (self->pending && !self->destroy_pending)
    {
        struct asig_osc_pending *entry = self->pending;
        self->pending = entry->next;
        self->pending_count--;
        asig_status status = entry->prepare ? entry->prepare(entry->object, &entry->message) : ASIG_OK;
        const char *types = asig_osc_message_get_types(&entry->message);
        if (status == ASIG_OK && (!types || strcmp(types, self->types) != 0))
        {
            status = ASIG_INVALID_ARGUMENT;
        }

        int transport_failure = 0;
        if (status == ASIG_OK && !self->destroy_pending &&
            lo_send_message(self->handle, self->path, entry->message.handle) < 0)
        {
            status = ASIG_IO_ERROR;
            transport_failure = 1;
        }

        release_entry(self, entry);
        if (status != ASIG_OK)
        {
            self->last_status = status;
            if (!transport_failure)
            {
                break;
            }
        }
    }

    self->processing = 0;
    asig_status status = self->last_status;
    if (self->destroy_pending)
    {
        asig_osc_data_send_destroy(self);
    }

    return status;
}

void *asig_osc_data_send_pending_object(const asig_osc_data_send *self, size_t index)
{
    if (!self)
    {
        return NULL;
    }

    const struct asig_osc_pending *entry = self->pending;
    while (entry && index--)
    {
        entry = entry->next;
    }

    return entry ? entry->object : NULL;
}

void asig_osc_data_send_destroy(asig_osc_data_send *self)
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

    self->destroy_pending = 1;
    if (self->stream.server)
    {
        asig_server_remove(self->stream.server, &self->stream);
    }
    while (self->pending)
    {
        struct asig_osc_pending *entry = self->pending;
        self->pending = entry->next;
        release_entry(self, entry);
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

    if (self->types)
    {
        self->allocator.free(self->allocator.context, self->types);
    }

    memset(self, 0, sizeof(*self));
}
