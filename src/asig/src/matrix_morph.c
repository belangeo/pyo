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

#include "matrix_morph.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Validate all prepared connections before any allocation or state change. */
static int sources_are_valid(asig_matrix *matrix, const asig_matrix *const *sources, size_t count)
{
    if (!asig_matrix_is_valid(matrix) || !sources || count < 2 || count > INT_MAX ||
        count > SIZE_MAX / sizeof(asig_matrix *))
    {
        return 0;
    }

    for (size_t i = 0; i < count; i++)
    {
        if (!asig_matrix_is_valid(sources[i]) || sources[i]->width != matrix->width ||
            sources[i]->height != matrix->height)
        {
            return 0;
        }
    }

    return 1;
}

static void process_callback(void *object)
{
    asig_matrix_morph_process(object);
}

asig_status asig_matrix_morph_init(
    asig_matrix_morph *self,
    double sample_rate,
    int frames,
    asig_matrix *matrix,
    const asig_stream *input,
    const asig_matrix *const *sources,
    size_t source_count,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!sources_are_valid(matrix, sources, source_count) || !asig_stream_is_valid(input, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->sources = selected.alloc(selected.context, source_count * sizeof(*self->sources));
    self->capacity = matrix->width * matrix->height;
    self->scratch = selected.alloc(selected.context, self->capacity * sizeof(asig_sample));
    if (!self->sources || !self->scratch)
    {
        asig_matrix_morph_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memcpy(self->sources, sources, source_count * sizeof(*self->sources));
    self->source_count = source_count;
    self->matrix = matrix;
    self->input = input;

    return ASIG_OK;
}

asig_status asig_matrix_morph_init_from_server(
    asig_matrix_morph *self,
    const asig_server *server,
    asig_matrix *matrix,
    const asig_stream *input,
    const asig_matrix *const *sources,
    size_t source_count,
    const asig_allocator *allocator
)
{
    return asig_matrix_morph_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        matrix,
        input,
        sources,
        source_count,
        allocator
    );
}

void asig_matrix_morph_process(asig_matrix_morph *self)
{
    if (!asig_matrix_is_valid(self->matrix))
    {
        return;
    }

    size_t width = self->matrix->width, height = self->matrix->height;
    if (width > self->capacity / height)
    {
        return;
    }

    asig_sample input = self->input->data[0];
    if (input < 0)
    {
        input = 0;
    }
    else if (input >= .999999)
    {
        input = .999999;
    }

    if (!isfinite(input))
    {
        return;
    }

    asig_sample interp = input * (self->source_count - 1);
    size_t x = (size_t)interp, y = x + 1;
    if (y >= self->source_count)
    {
        return;
    }

    const asig_matrix *first = self->sources[x], *second = self->sources[y];
    if (!asig_matrix_is_valid(first) || !asig_matrix_is_valid(second) || first->width != width ||
        first->height != height || second->width != width || second->height != height)
    {
        return;
    }

#ifdef ASIG_USE_DOUBLE
    interp = fmod(interp, 1.0);
#else
    interp = fmodf(interp, 1.0);
#endif // ASIG_USE_DOUBLE

    asig_sample interp1 = 1. - interp;
    for (size_t row = 0; row < height; row++)
    {
        for (size_t column = 0; column < width; column++)
        {
            self->scratch[row * width + column] = first->data[row][column] * interp1 +
                second->data[row][column] * interp;
        }
    }

    asig_matrix_record_chunk(self->matrix, self->scratch, (int)(width * height));
}

asig_status asig_matrix_morph_set_matrix(asig_matrix_morph *self, asig_matrix *matrix)
{
    if (!self || !self->base.data || !sources_are_valid(matrix, self->sources, self->source_count))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    size_t capacity = matrix->width * matrix->height;
    if (capacity > self->capacity)
    {
        asig_sample *scratch = self->base.allocator.alloc(self->base.allocator.context, capacity * sizeof(asig_sample));
        if (!scratch)
        {
            return ASIG_OUT_OF_MEMORY;
        }

        self->base.allocator.free(self->base.allocator.context, self->scratch);
        self->scratch = scratch;
        self->capacity = capacity;
    }

    self->capacity = capacity;
    self->matrix = matrix;

    return ASIG_OK;
}

asig_status asig_matrix_morph_set_sources(
    asig_matrix_morph *self,
    const asig_matrix *const *sources,
    size_t source_count
)
{
    if (!self || !self->base.data || !sources_are_valid(self->matrix, sources, source_count))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    const asig_matrix **replacement = self->base.allocator.alloc(
        self->base.allocator.context,
        source_count * sizeof(*replacement)
    );
    if (!replacement)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memcpy(replacement, sources, source_count * sizeof(*replacement));
    self->base.allocator.free(self->base.allocator.context, self->sources);
    self->sources = replacement;
    self->source_count = source_count;

    return ASIG_OK;
}

asig_status asig_matrix_morph_set_input(asig_matrix_morph *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

void asig_matrix_morph_destroy(asig_matrix_morph *self)
{
    if (!self)
    {
        return;
    }

    if (self->sources)
    {
        self->base.allocator.free(self->base.allocator.context, self->sources);
    }

    if (self->scratch)
    {
        self->base.allocator.free(self->base.allocator.context, self->scratch);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}
