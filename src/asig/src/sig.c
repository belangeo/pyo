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

#include "sig.h"
#include "sig_internal.h"

void asig_sig_process(asig_sig *self)
{
    if (self->value_stream)
    {
        const asig_sample *input = self->value_stream->data;
        for (int i = 0; i < self->base.bufsize; i++)
        {
            self->base.data[i] = input[i];
        }
    }
    else
    {
        asig_sample value = (asig_sample)self->value;
        for (int i = 0; i < self->base.bufsize; i++)
        {
            self->base.data[i] = value;
        }
    }

    self->base.postprocess(&self->base);
}

/* Native scheduling callback carries an opaque concrete owner. */
static void process_callback(void *object)
{
    asig_sig_process(object);
}

asig_status asig_sig_init(asig_sig *self, double sample_rate, int frames, const asig_allocator *allocator)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self,0,sizeof(*self));
    asig_status status = asig_object_init(&self->base,sample_rate,frames,&selected,process_callback,self);
    if (status != ASIG_OK)
    {
        return status;
    }

    return ASIG_OK;
}

asig_status asig_sig_init_from_server(asig_sig *self, const asig_server *server, const asig_allocator *allocator)
{
    return asig_sig_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size( server ) : 0,
        allocator
    );
}

asig_status asig_sig_set_value(asig_sig *self, double value, const asig_stream *source)
{
    if (!self || (source && !asig_stream_is_valid(source,self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->value = value;
    self->value_stream = source;

    return ASIG_OK;
}

void asig_sig_destroy(asig_sig *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self,0,sizeof(*self));
}
