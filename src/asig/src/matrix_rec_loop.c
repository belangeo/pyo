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

#include "matrix_rec_loop.h"

#include <string.h>

static void process_callback(void *object)
{
    asig_matrix_rec_loop_process(object);
}

asig_status asig_matrix_rec_loop_init(
    asig_matrix_rec_loop *self,
    double sample_rate,
    int frames,
    asig_matrix *matrix,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_matrix_is_valid(matrix) || !asig_stream_is_valid(input, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->triggers = selected.alloc(selected.context, (size_t)frames * sizeof(asig_sample));
    self->scratch = selected.alloc(selected.context, (size_t)frames * sizeof(asig_sample));
    if (!self->triggers || !self->scratch)
    {
        asig_matrix_rec_loop_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->triggers, 0, (size_t)frames * sizeof(asig_sample));
    self->matrix = matrix;
    self->input = input;
    asig_stream_init(&self->trigger_stream, frames, self->triggers, NULL, NULL);

    return ASIG_OK;
}

asig_status asig_matrix_rec_loop_init_from_server(
    asig_matrix_rec_loop *self,
    const asig_server *server,
    asig_matrix *matrix,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_matrix_rec_loop_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        matrix,
        input,
        allocator
    );
}

void asig_matrix_rec_loop_process(asig_matrix_rec_loop *self)
{
    if (!asig_matrix_is_valid(self->matrix))
    {
        memset(self->triggers, 0, (size_t)self->base.bufsize * sizeof(asig_sample));

        return;
    }

    size_t size = self->matrix->width * self->matrix->height;
    for (int i = 0; i < self->base.bufsize; i++)
    {
        self->triggers[i] = 0;
        self->scratch[i] = self->input->data[i];
        if (self->pointer >= size)
        {
            self->pointer = 0;
            self->triggers[i] = 1;
        }
        else
        {
            self->pointer++;
        }
    }

    asig_matrix_record_chunk(self->matrix, self->scratch, self->base.bufsize);
}

asig_status asig_matrix_rec_loop_set_matrix(asig_matrix_rec_loop *self, asig_matrix *matrix)
{
    if (!self || !self->base.data || !asig_matrix_is_valid(matrix))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->matrix = matrix;

    return ASIG_OK;
}

asig_status asig_matrix_rec_loop_set_input(asig_matrix_rec_loop *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

void asig_matrix_rec_loop_destroy(asig_matrix_rec_loop *self)
{
    if (!self)
    {
        return;
    }

    if (self->triggers)
    {
        self->base.allocator.free(self->base.allocator.context, self->triggers);
    }

    if (self->scratch)
    {
        self->base.allocator.free(self->base.allocator.context, self->scratch);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}
