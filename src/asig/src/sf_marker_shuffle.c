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

#include "sf_marker_shuffle.h"

#include <string.h>

/* The scheduler retains only the opaque channel-view owner pointer. */
static void process_callback(void *object)
{
    asig_sf_marker_shuffle_process(object);
}

asig_status asig_sf_marker_shuffle_init(
    asig_sf_marker_shuffle *self,
    double sample_rate,
    int frames,
    const asig_sf_marker_shuffler *producer,
    size_t channel,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    const asig_stream *source = producer ? asig_multi_output_get_output(&producer->base,channel) : NULL;
    memset(self,0,sizeof(*self));
    if (!asig_stream_is_valid(source,frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base,sample_rate,frames,&selected,process_callback,self);
    if (status == ASIG_OK)
    {
        self->source = source;
    }

    return status;
}

void asig_sf_marker_shuffle_process(asig_sf_marker_shuffle *self)
{
    memmove(self->base.data,self->source->data,(size_t)self->base.bufsize*sizeof(*self->base.data));
    self->base.postprocess(&self->base);
}

void asig_sf_marker_shuffle_destroy(asig_sf_marker_shuffle *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self,0,sizeof(*self));
}
