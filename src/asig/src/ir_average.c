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

#include "ir_average.h"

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

static void ir_average_create_impulse(asig_ir_average *self)
{
    int i;
    asig_sample val, sum;
    sum = 0.0;

    for (i = 0; i < self->size; i++)
    {
        self->input_tmp[i] = 0.0;
        val = 0.42 - 0.5 * FIR_COS(6.283185307179586476925286766559 * i / self->order) + 0.08 * FIR_COS(2.0 * 6.283185307179586476925286766559 * i / self->order);
        self->impulse[i] = val;
        sum += val;
    }

    for (i = 0; i < self->size; i++)
    {
        self->impulse[i] /= sum;
    }
}


static void ir_average_filters(asig_ir_average *self)
{
    int i, j, tmp_count;

    const asig_sample *in = self->input->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = 0.0;
        tmp_count = self->count;

        for (j = 0; j < self->size; j++)
        {
            if (tmp_count < 0)
            {
                tmp_count += self->size;
            }

            self->base.data[i] += self->input_tmp[tmp_count--] * self->impulse[j];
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
    asig_ir_average_process(object);
}

asig_status asig_ir_average_init(
    asig_ir_average *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int order,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (order <= 0 || order >= INT_MAX - 1)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    order += order % 2;
    int size = order + 1;
    if ((size_t)size > SIZE_MAX / sizeof(asig_sample))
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
    self->order = order;
    self->input_tmp = selected.alloc(selected.context, (size_t)size * sizeof(asig_sample));
    if (!self->input_tmp)
    {
        asig_ir_average_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->input_tmp, 0, (size_t)size * sizeof(asig_sample));
    self->impulse = selected.alloc(selected.context, (size_t)size * sizeof(asig_sample));
    if (!self->impulse)
    {
        asig_ir_average_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->impulse, 0, (size_t)size * sizeof(asig_sample));
    ir_average_create_impulse(self);

    return ASIG_OK;
}

asig_status asig_ir_average_init_from_server(
    asig_ir_average *self,
    const asig_server *server,
    const asig_stream *input,
    int order,
    const asig_allocator *allocator
)
{
    return asig_ir_average_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        order,
        allocator
    );
}

void asig_ir_average_destroy(asig_ir_average *self)
{
    if (!self)
    {
        return;
    }

    if (self->input_tmp)
    {
        self->base.allocator.free(self->base.allocator.context, self->input_tmp);
    }

    if (self->impulse)
    {
        self->base.allocator.free(self->base.allocator.context, self->impulse);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_ir_average_set_input(asig_ir_average *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize) || input->data == self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

void asig_ir_average_process(asig_ir_average *self)
{
    ir_average_filters(self);
    self->base.postprocess(&self->base);
}
