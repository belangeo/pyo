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

#include "matrix_pointer.h"

#include <string.h>

static void matrix_pointer_callback(void *object)
{
    asig_matrix_pointer_process(object);
}

asig_status asig_matrix_pointer_init(
    asig_matrix_pointer *self,
    double sample_rate,
    int frames,
    const asig_matrix *matrix,
    const asig_stream *x,
    const asig_stream *y,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    /* Copy before clearing in case the supplied descriptor belongs to self. */
    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_allocator_is_valid(&selected) || !asig_matrix_is_valid(matrix) ||
        !asig_stream_is_valid(x, frames) || !asig_stream_is_valid(y, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, matrix_pointer_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->matrix = matrix;
    self->x = x;
    self->y = y;

    return ASIG_OK;
}

asig_status asig_matrix_pointer_init_from_server(
    asig_matrix_pointer *self,
    const asig_server *server,
    const asig_matrix *matrix,
    const asig_stream *x,
    const asig_stream *y,
    const asig_allocator *allocator
)
{
    return asig_matrix_pointer_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        matrix,
        x,
        y,
        allocator
    );
}

void asig_matrix_pointer_destroy(asig_matrix_pointer *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_matrix_pointer_process(asig_matrix_pointer *self)
{
    for (int i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = asig_matrix_interpolate(self->matrix, self->x->data[i], self->y->data[i]);
    }

    self->base.postprocess(&self->base);
}

asig_status asig_matrix_pointer_set_matrix(asig_matrix_pointer *self, const asig_matrix *matrix)
{
    if (!self || !asig_matrix_is_valid(matrix))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->matrix = matrix;

    return ASIG_OK;
}

asig_status asig_matrix_pointer_set_x(asig_matrix_pointer *self, const asig_stream *source)
{
    if (!self || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->x = source;

    return ASIG_OK;
}

asig_status asig_matrix_pointer_set_y(asig_matrix_pointer *self, const asig_stream *source)
{
    if (!self || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->y = source;

    return ASIG_OK;
}
