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

#include "object.h"
#include "server.h"

#include <string.h>

static void post_ii(asig_object *object)
{
    asig_param mul = {(asig_sample)object->mul, NULL}, add = {(asig_sample)object->add, NULL};
    object->postprocess_kernel(object->data, object->bufsize, mul, add);
}

static void post_ai(asig_object *object)
{
    asig_param mul = {0, object->mul_stream->data}, add = {(asig_sample)object->add, NULL};
    object->postprocess_kernel(object->data, object->bufsize, mul, add);
}

static void post_ia(asig_object *object)
{
    asig_param mul = {(asig_sample)object->mul, NULL}, add = {0, object->add_stream->data};
    object->postprocess_kernel(object->data, object->bufsize, mul, add);
}

static void post_aa(asig_object *object)
{
    asig_param mul = {0, object->mul_stream->data}, add = {0, object->add_stream->data};
    object->postprocess_kernel(object->data, object->bufsize, mul, add);
}

static void select_postprocess(asig_object *object)
{
    static void (*const functions[2][2])(asig_object *) = {
        {post_ii, post_ia}, {post_ai, post_aa}
    };
    object->postprocess_kernel = asig_postprocess_select(object->mul_mode, object->add_mode);
    object->postprocess = functions[object->mul_mode != 0][object->add_mode != 0];
}

asig_status asig_object_init(
    asig_object *self,
    double sample_rate,
    int frames,
    const asig_allocator *allocator,
    void (*process)(void *object),
    void *object
)
{
    asig_allocator selected;

    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    /* Preserve an allocator descriptor stored inside self before clearing it. */
    selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));

    if (!asig_allocator_is_valid(&selected))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (!asig_sample_rate_is_valid(sample_rate) || frames <= 0 ||
        (size_t)frames > SIZE_MAX / sizeof(asig_sample))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->allocator = selected;
    self->data = self->allocator.alloc(self->allocator.context, (size_t)frames * sizeof(*self->data));
    if (!self->data)
    {
        memset(self, 0, sizeof(*self));
        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->data, 0, (size_t)frames * sizeof(*self->data));
    self->sr = sample_rate;
    self->bufsize = frames;
    self->mul = 1;

    select_postprocess(self);

    asig_stream_init(&self->stream, frames, self->data, process, object);

    return ASIG_OK;
}

void asig_object_destroy(asig_object *object)
{
    if (!object)
        return;

    if (object->stream.server)
        asig_server_remove(object->stream.server, &object->stream);

    if (object->data)
        object->allocator.free(object->allocator.context, object->data);

    memset(object, 0, sizeof(*object));
}

void asig_object_set_mul(asig_object *object, double value)
{
    object->mul = value;
    object->mul_stream = NULL;
    object->mul_mode = 0;
    select_postprocess(object);
}

void asig_object_set_add(asig_object *object, double value)
{
    object->add = value;
    object->add_stream = NULL;
    object->add_mode = 0;
    select_postprocess(object);
}

void asig_object_set_sub(asig_object *object, double value)
{
    asig_object_set_add(object, -value);
}

void asig_object_set_div(asig_object *object, double value)
{
    if (value != 0)
        asig_object_set_mul(object, 1.0 / value);
}

void asig_object_set_mul_stream(asig_object *object, const asig_stream *source)
{
    object->mul_stream = source;
    object->mul_mode = source ? 1 : 0;
    select_postprocess(object);
}

void asig_object_set_add_stream(asig_object *object, const asig_stream *source)
{
    object->add_stream = source;
    object->add_mode = source ? 1 : 0;
    select_postprocess(object);
}

void asig_object_set_sub_stream(asig_object *object, const asig_stream *source)
{
    object->add_stream = source;
    object->add_mode = source ? 2 : 0;
    select_postprocess(object);
}

void asig_object_set_div_stream(asig_object *object, const asig_stream *source)
{
    object->mul_stream = source;
    object->mul_mode = source ? 2 : 0;
    select_postprocess(object);
}

void asig_object_play(asig_object *object)
{
    asig_stream_start(&object->stream, 0, 0, object->stream.chnl, 0);
}

void asig_object_out(asig_object *object, int channel)
{
    asig_stream_start(&object->stream, 0, 0, channel, 1);
}

void asig_object_stop(asig_object *object)
{
    asig_stream_stop(&object->stream);
}
