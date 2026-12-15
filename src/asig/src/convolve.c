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

#include "convolve.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Precision-selected sin operation. */
#ifdef ASIG_USE_DOUBLE
#define FIR_SIN sin
#else
#define FIR_SIN sinf
#endif // ASIG_USE_DOUBLE

/* Precision-selected cos operation. */
#ifdef ASIG_USE_DOUBLE
#define FIR_COS cos
#else
#define FIR_COS cosf
#endif // ASIG_USE_DOUBLE

/* Precision-selected fabs operation. */
#ifdef ASIG_USE_DOUBLE
#define FIR_FABS fabs
#else
#define FIR_FABS fabsf
#endif // ASIG_USE_DOUBLE

static void convolve_filters(asig_convolve *self)
{
    int i, j, tmp_count;
    const asig_sample *in = self->input->data;

    asig_sample *impulse = self->table->data;
    size_t impulse_size = self->table->size;
    int convolution_size = impulse_size < (size_t)self->size ? (int)impulse_size : self->size;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = 0.0;
        tmp_count = self->count;

        for (j = 0; j < convolution_size; j++)
        {
            if (tmp_count < 0)
            {
                tmp_count += self->size;
            }

            self->base.data[i] += self->input_tmp[tmp_count--] * impulse[j];
        }

        self->count++;

        if (self->count == self->size)
        {
            self->count = 0;
        }

        self->input_tmp[self->count] = in[i];
    }
}

static void process_callback(void *object)
{
    asig_convolve_process(object);
}

asig_status asig_convolve_init(
    asig_convolve *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_table *table,
    int size,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (size <= 0 || (size_t)size > SIZE_MAX / sizeof(asig_sample) || !table || !table->data ||
        !asig_table_size_is_valid(table->size))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (!asig_stream_is_valid(input, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input = input;
    self->size = size;
    self->table = table;
    self->input_tmp = selected.alloc(selected.context, (size_t)size * sizeof(asig_sample));
    if (!self->input_tmp)
    {
        asig_convolve_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->input_tmp, 0, (size_t)size * sizeof(asig_sample));

    return ASIG_OK;
}

asig_status asig_convolve_init_from_server(
    asig_convolve *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_table *table,
    int size,
    const asig_allocator *allocator
)
{
    return asig_convolve_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        table,
        size,
        allocator
    );
}

void asig_convolve_destroy(asig_convolve *self)
{
    if (!self)
    {
        return;
    }

    if (self->input_tmp)
    {
        self->base.allocator.free(self->base.allocator.context, self->input_tmp);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_convolve_set_input(asig_convolve *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize) || input->data == self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_convolve_set_table(asig_convolve *self, const asig_table *table)
{
    if (!self || !self->base.data || !table || !table->data || !asig_table_size_is_valid(table->size))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->table = table;

    return ASIG_OK;
}

void asig_convolve_process(asig_convolve *self)
{
    convolve_filters(self);
    self->base.postprocess(&self->base);
}
