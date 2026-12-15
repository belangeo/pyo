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

#include "osc_data_receive.h"
#include "osc_network_internal.h"

static void clear_patterns(asig_osc_data_receive *self)
{
    for (size_t i = 0; i < self->pattern_count; i++)
    {
        self->allocator.free(self->allocator.context, self->patterns[i]);
    }

    if (self->patterns)
    {
        self->allocator.free(self->allocator.context, self->patterns);
    }

    self->patterns = NULL;
    self->pattern_count = 0;
}

asig_status asig_osc_data_receive_set_patterns(
    asig_osc_data_receive *self,
    const char *const *patterns,
    size_t count
)
{
    if (!self || !asig_allocator_is_valid(&self->allocator) || self->destroy_pending ||
        (count && !patterns) || count > SIZE_MAX / sizeof(char *))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    int unchanged = count == self->pattern_count;
    for (size_t i = 0; i < count; i++)
    {
        if (!osc_valid_path(patterns[i]))
        {
            return ASIG_INVALID_ARGUMENT;
        }

        if (unchanged && strcmp(self->patterns[i], patterns[i]) != 0)
        {
            unchanged = 0;
        }
    }

    if (unchanged)
    {
        return ASIG_OK;
    }

    char **prepared = count ? self->allocator.alloc(self->allocator.context, count * sizeof(*prepared)) : NULL;
    if (count && !prepared)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    for (size_t i = 0; i < count; i++)
    {
        prepared[i] = osc_copy_string(&self->allocator, patterns[i]);
        if (!prepared[i])
        {
            for (size_t j = 0; j < i; j++)
            {
                self->allocator.free(self->allocator.context, prepared[j]);
            }

            self->allocator.free(self->allocator.context, prepared);

            return ASIG_OUT_OF_MEMORY;
        }
    }

    clear_patterns(self);
    self->patterns = prepared;
    self->pattern_count = count;

    return ASIG_OK;
}

static int receive_message(
    const char *path,
    const char *types,
    lo_arg **args,
    int argc,
    lo_message message,
    void *object
)
{
    asig_osc_data_receive *self = object;
    (void)message;
    if (self->destroy_pending || self->last_status != ASIG_OK || !types || argc < 0 ||
        (size_t)argc > SIZE_MAX / sizeof(asig_osc_value))
    {
        return 0;
    }

    if (self->prepare)
    {
        self->last_status = self->prepare(self->object);
        if (self->last_status != ASIG_OK || self->destroy_pending)
        {
            return 0;
        }
    }

    int matched = 0;
    for (size_t i = 0; i < self->pattern_count; i++)
    {
        if (lo_pattern_match(path, self->patterns[i]))
        {
            matched = 1;
            break;
        }
    }

    if (!matched)
    {
        return 0;
    }

    for (int i = 0; i < argc; i++)
    {
        if (!strchr("ihfdsbmcTFN", types[i]))
        {
            return 0;
        }
    }

    asig_osc_value *values = argc ? self->allocator.alloc(
        self->allocator.context,
        (size_t)argc * sizeof(*values)
    ) : NULL;
    if (argc && !values)
    {
        self->last_status = ASIG_OUT_OF_MEMORY;

        return 0;
    }

    if (values)
    {
        memset(values, 0, (size_t)argc * sizeof(*values));
    }

    for (int i = 0; i < argc; i++)
    {
        values[i].type = (asig_osc_type)types[i];
        switch (values[i].type)
        {
            case ASIG_OSC_INT32:
                memcpy(&values[i].value.int32_value, args[i], sizeof(int32_t));
                break;
            case ASIG_OSC_INT64:
                memcpy(&values[i].value.int64_value, args[i], sizeof(int64_t));
                break;
            case ASIG_OSC_FLOAT:
                memcpy(&values[i].value.float_value, args[i], sizeof(float));
                break;
            case ASIG_OSC_DOUBLE:
                memcpy(&values[i].value.double_value, args[i], sizeof(double));
                break;
            case ASIG_OSC_STRING:
                values[i].value.string_value = &args[i]->s;
                break;
            case ASIG_OSC_CHAR:
                values[i].value.character = (uint8_t)args[i]->c;
                break;
            case ASIG_OSC_MIDI:
                memcpy(values[i].value.midi, args[i]->m, 4);
                break;
            case ASIG_OSC_BLOB:
                values[i].value.blob.size = lo_blob_datasize((lo_blob)args[i]);
                values[i].value.blob.data = lo_blob_dataptr((lo_blob)args[i]);
                break;
            case ASIG_OSC_TRUE:
            case ASIG_OSC_FALSE:
            case ASIG_OSC_NIL:
                break;
        }
    }

    self->callback(self->object, path, values, (size_t)argc);
    if (values)
    {
        self->allocator.free(self->allocator.context, values);
    }

    return 0;
}

static void process_callback(void *object)
{
    asig_osc_data_receive_process(object);
}

asig_status asig_osc_data_receive_init(
    asig_osc_data_receive *self,
    double sample_rate,
    int frames,
    int port,
    const char *const *patterns,
    size_t count,
    asig_osc_callback callback,
    asig_osc_filter_prepare prepare,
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
    self->allocator = selected;
    if (!asig_allocator_is_valid(&selected) || !asig_sample_rate_is_valid(sample_rate) ||
        frames <= 0 || port < 0 || port > 65535 || !callback)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_osc_data_receive_set_patterns(self, patterns, count);
    if (status != ASIG_OK)
    {
        return status;
    }

    char service[6];
    snprintf(service, sizeof(service), "%d", port);
    self->handle = lo_server_new(port ? service : NULL, NULL);
    if (!self->handle)
    {
        asig_osc_data_receive_destroy(self);

        return ASIG_IO_ERROR;
    }

    if (!lo_server_add_method(self->handle, NULL, NULL, receive_message, self))
    {
        asig_osc_data_receive_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    self->callback = callback;
    self->prepare = prepare;
    self->object = object;
    self->sr = sample_rate;
    self->bufsize = frames;
    asig_stream_init(&self->stream, frames, NULL, process_callback, self);

    return ASIG_OK;
}

asig_status asig_osc_data_receive_init_from_server(
    asig_osc_data_receive *self,
    const asig_server *server,
    int port,
    const char *const *patterns,
    size_t count,
    asig_osc_callback callback,
    asig_osc_filter_prepare prepare,
    void *object,
    const asig_allocator *allocator
)
{
    return asig_osc_data_receive_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        port,
        patterns,
        count,
        callback,
        prepare,
        object,
        allocator
    );
}

asig_status asig_osc_data_receive_process(asig_osc_data_receive *self)
{
    if (!self || !self->handle || self->processing || self->destroy_pending)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->processing = 1;
    self->last_status = ASIG_OK;
    int received;
    do
    {
        received = lo_server_recv_noblock(self->handle, 0);
    }
    while (received > 0 && !self->destroy_pending && self->last_status == ASIG_OK);
    if (received < 0)
    {
        self->last_status = ASIG_IO_ERROR;
    }

    self->processing = 0;
    asig_status status = self->last_status;
    if (self->destroy_pending)
    {
        asig_osc_data_receive_destroy(self);
    }

    return status;
}

int asig_osc_data_receive_get_port(asig_osc_data_receive *self)
{
    return self && self->handle ? lo_server_get_port(self->handle) : 0;
}

void asig_osc_data_receive_destroy(asig_osc_data_receive *self)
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

    if (self->stream.server)
    {
        asig_server_remove(self->stream.server, &self->stream);
    }

    if (self->handle)
    {
        lo_server_free(self->handle);
    }

    clear_patterns(self);
    memset(self, 0, sizeof(*self));
}
