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

#include "ir_fm.h"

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

static void ir_fm_create_impulse(asig_ir_fm *self, asig_sample carrier, asig_sample ratio, asig_sample index)
{
    int i;
    asig_sample val, sum, invSum, env, mod, fc, bw, modamp;

    if (carrier < 1)
    {
        carrier = 1.0;
    }
    else if (carrier > (self->base.sr * 0.5))
    {
        carrier = self->base.sr * 0.5;
    }

    if (ratio < 0.0001)
    {
        ratio = 0.0001;
    }
    else if (ratio > (self->base.sr * 0.5))
    {
        ratio = self->base.sr * 0.5;
    }

    if (index < 0)
    {
        index = 0.0;
    }

    fc = carrier / self->base.sr * self->order;
    bw = carrier * ratio / self->base.sr * self->order;
    modamp = index * 6.283185307179586476925286766559 * bw / self->order;
    sum = 0.0;

    for (i = 0; i < self->size; i++)
    {
        env = 0.5 * (1.0 - FIR_COS(6.283185307179586476925286766559 * i / self->order));
        mod = modamp * FIR_SIN(6.283185307179586476925286766559 * bw * i / self->order);
        val = FIR_SIN(6.283185307179586476925286766559 * (fc + mod) * i / self->order) * env;
        sum += FIR_FABS(val);
        self->impulse[i] = val;
    }

    invSum = 1.0 / sum;

    for (i = 0; i < self->size; i++)
    {
        self->impulse[i] *= invSum;
    }
}


static void ir_fm_filters(asig_ir_fm *self)
{
    int i, j, tmp_count;
    asig_sample carrier, ratio, index;

    const asig_sample *in = self->input->data;

    if (self->carrier_stream == NULL)
    {
        carrier = self->carrier;
    }
    else
    {
        asig_sample *car = self->carrier_stream->data;
        carrier = car[0];
    }

    if (self->ratio_stream == NULL)
    {
        ratio = self->ratio;
    }
    else
    {
        asig_sample *rat = self->ratio_stream->data;
        ratio = rat[0];
    }

    if (self->index_stream == NULL)
    {
        index = self->index;
    }
    else
    {
        asig_sample *ind = self->index_stream->data;
        index = ind[0];
    }

    if (carrier != self->last_carrier || ratio != self->last_ratio || index != self->last_index)
    {
        ir_fm_create_impulse(self, carrier, ratio, index);
        self->last_carrier = carrier;
        self->last_ratio = ratio;
        self->last_index = index;
    }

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
    asig_ir_fm_process(object);
}

asig_status asig_ir_fm_init(
    asig_ir_fm *self,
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
        asig_ir_fm_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->input_tmp, 0, (size_t)size * sizeof(asig_sample));
    self->impulse = selected.alloc(selected.context, (size_t)size * sizeof(asig_sample));
    if (!self->impulse)
    {
        asig_ir_fm_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->impulse, 0, (size_t)size * sizeof(asig_sample));
    self->carrier = 1000;
    self->last_carrier = -1;
    self->ratio = 0.5;
    self->last_ratio = -1;
    self->index = 3;
    self->last_index = -1;

    return ASIG_OK;
}

asig_status asig_ir_fm_init_from_server(
    asig_ir_fm *self,
    const asig_server *server,
    const asig_stream *input,
    int order,
    const asig_allocator *allocator
)
{
    return asig_ir_fm_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        order,
        allocator
    );
}

void asig_ir_fm_destroy(asig_ir_fm *self)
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

asig_status asig_ir_fm_set_input(asig_ir_fm *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize) || input->data == self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_ir_fm_set_carrier(asig_ir_fm *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->carrier = value;
    self->carrier_stream = NULL;

    return ASIG_OK;
}

asig_status asig_ir_fm_set_carrier_stream(asig_ir_fm *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->carrier_stream = source;

    return ASIG_OK;
}

asig_status asig_ir_fm_set_ratio(asig_ir_fm *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->ratio = value;
    self->ratio_stream = NULL;

    return ASIG_OK;
}

asig_status asig_ir_fm_set_ratio_stream(asig_ir_fm *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->ratio_stream = source;

    return ASIG_OK;
}

asig_status asig_ir_fm_set_index(asig_ir_fm *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->index = value;
    self->index_stream = NULL;

    return ASIG_OK;
}

asig_status asig_ir_fm_set_index_stream(asig_ir_fm *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->index_stream = source;

    return ASIG_OK;
}

void asig_ir_fm_process(asig_ir_fm *self)
{
    ir_fm_filters(self);
    self->base.postprocess(&self->base);
}
