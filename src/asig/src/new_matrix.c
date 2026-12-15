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

#include "new_matrix.h"

#include <string.h>

asig_status asig_new_matrix_init(asig_new_matrix *self, size_t width, size_t height, const asig_allocator *allocator)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    /* Preserve an allocator stored inside self before clearing the object. */
    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_allocator_is_valid(&selected) || !asig_matrix_size_is_valid(width, height))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->allocator = selected;
    self->matrix.data = selected.alloc(selected.context, (height + 1) * sizeof(*self->matrix.data));
    if (!self->matrix.data)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    self->samples = selected.alloc(selected.context, (width + 1) * (height + 1) * sizeof(*self->samples));
    if (!self->samples)
    {
        asig_new_matrix_destroy(self);
        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->samples, 0, (width + 1) * (height + 1) * sizeof(*self->samples));
    for (size_t y = 0; y <= height; y++)
    {
        self->matrix.data[y] = self->samples + y * (width + 1);
    }

    self->matrix.width = width;
    self->matrix.height = height;
    return ASIG_OK;
}

/* Prepare complete replacement storage before updating the stable descriptor. */
static asig_status replace_storage(asig_new_matrix *self, size_t width, size_t height, const asig_sample *values)
{
    asig_new_matrix replacement;
    asig_status status = asig_new_matrix_init(&replacement, width, height, &self->allocator);
    if (status != ASIG_OK)
    {
        asig_new_matrix_destroy(&replacement);
        return status;
    }

    if (values)
    {
        asig_matrix_set(&replacement.matrix, values);
    }
    else
    {
        size_t rows = height < self->matrix.height ? height : self->matrix.height;
        size_t columns = width < self->matrix.width ? width : self->matrix.width;
        for (size_t y = 0; y < rows; y++)
        {
            memcpy(replacement.matrix.data[y], self->matrix.data[y], columns * sizeof(*self->samples));
        }
    }

    replacement.matrix.x_pointer = self->matrix.x_pointer % width;
    replacement.matrix.y_pointer = self->matrix.y_pointer % height;
    asig_new_matrix previous = *self;
    *self = replacement;
    asig_new_matrix_destroy(&previous);
    return ASIG_OK;
}

asig_status asig_new_matrix_resize(asig_new_matrix *self, size_t width, size_t height)
{
    if (!self || !asig_matrix_is_valid(&self->matrix) || !asig_matrix_size_is_valid(width, height))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (self->matrix.width == width && self->matrix.height == height)
    {
        return ASIG_OK;
    }

    return replace_storage(self, width, height, NULL);
}

asig_status asig_new_matrix_replace(asig_new_matrix *self, size_t width, size_t height, const asig_sample *values)
{
    if (!self || !values || !asig_matrix_is_valid(&self->matrix) || !asig_matrix_size_is_valid(width, height))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    return replace_storage(self, width, height, values);
}

void asig_new_matrix_destroy(asig_new_matrix *self)
{
    if (!self)
    {
        return;
    }

    if (self->samples)
    {
        self->allocator.free(self->allocator.context, self->samples);
    }

    if (self->matrix.data)
    {
        self->allocator.free(self->allocator.context, self->matrix.data);
    }

    memset(self, 0, sizeof(*self));
}
