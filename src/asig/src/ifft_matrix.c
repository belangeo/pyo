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

#include "ifft_matrix.h"

#include <math.h>
#include <string.h>

/* Precision-selected spectral operations. */
#ifdef ASIG_USE_DOUBLE
#define SPECTRAL_SQRT sqrt
#define SPECTRAL_COS cos
#define SPECTRAL_SIN sin
#else
#define SPECTRAL_SQRT sqrtf
#define SPECTRAL_COS cosf
#define SPECTRAL_SIN sinf
#endif // ASIG_USE_DOUBLE

static void ifft_matrix_callback(void *object)
{
    asig_ifft_matrix_process(object);
}

asig_status asig_ifft_matrix_set_size(asig_ifft_matrix *self, int size, int hopsize)
{
    if (!self || !self->base.allocator.alloc || !asig_fft_size_is_valid(size) || hopsize < 0 || hopsize >= size)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    int twiddle_count = size / 8 > 0 ? size / 8 : 1;
    size_t count = (size_t)size * 3 + (size_t)twiddle_count * 4;
    asig_sample *storage = self->base.allocator.alloc(self->base.allocator.context, count * sizeof(*storage));
    if (!storage)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memset(storage, 0, count * sizeof(*storage));
    asig_sample *twiddle[4];
    for (int row = 0; row < 4; row++)
    {
        twiddle[row] = storage + (size_t)size * 3 + (size_t)row * twiddle_count;
    }

    asig_fft_compute_twiddle(twiddle, size);
    asig_window_generate(storage + (size_t)size * 2, (size_t)size, self->window_type);

    asig_sample *previous = self->storage;
    self->storage = storage;
    self->inframe = storage;
    self->outframe = storage + size;
    self->window = storage + (size_t)size * 2;

    memcpy(self->twiddle, twiddle, sizeof(twiddle));

    self->size = size;
    self->hsize = size / 2;
    self->hopsize = hopsize;
    self->incount = -hopsize;

    if (previous)
    {
        self->base.allocator.free(self->base.allocator.context, previous);
    }

    return ASIG_OK;
}

asig_status asig_ifft_matrix_init(
    asig_ifft_matrix *self,
    double sample_rate,
    int frames,
    const asig_matrix *matrix,
    const asig_stream *index,
    const asig_stream *phase,
    int size,
    int hopsize,
    asig_window_type window_type,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    /* Preserve callbacks embedded in self before clearing the object. */
    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_allocator_is_valid(&selected) || !asig_fft_size_is_valid(size) || hopsize < 0 || hopsize >= size ||
        !asig_matrix_is_valid(matrix) ||
        !asig_stream_is_valid(index, frames) || !asig_stream_is_valid(phase, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(
        &self->base,
        sample_rate,
        frames,
        &selected,
        ifft_matrix_callback,
        self
    );
    if (status != ASIG_OK)
    {
        return status;
    }

    self->window_type = window_type;
    status = asig_ifft_matrix_set_size(self, size, hopsize);
    if (status != ASIG_OK)
    {
        asig_ifft_matrix_destroy(self);
        return status;
    }

    self->matrix = matrix;
    self->index = index;
    self->phase = phase;

    return ASIG_OK;
}

asig_status asig_ifft_matrix_init_from_server(
    asig_ifft_matrix *self,
    const asig_server *server,
    const asig_matrix *matrix,
    const asig_stream *index,
    const asig_stream *phase,
    int size,
    int hopsize,
    asig_window_type window_type,
    const asig_allocator *allocator
)
{
    return asig_ifft_matrix_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        matrix,
        index,
        phase,
        size,
        hopsize,
        window_type,
        allocator
    );
}

void asig_ifft_matrix_process(asig_ifft_matrix *self)
{
    int i;
    asig_sample data, amp, phase, real, imag, pos;

    const asig_sample *ind = self->index->data;
    const asig_sample *ph = self->phase->data;

    int yWidth = self->matrix->height;
    asig_sample yScaling = (asig_sample)yWidth / self->hsize;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (self->incount >= 0)
        {
            if (self->incount < self->hsize)
            {
                pos = 1.0 - SPECTRAL_SQRT((asig_sample)self->incount * yScaling / yWidth);
                amp = asig_matrix_interpolate(self->matrix, ind[i], pos) * 0.5 + 0.5;
                phase = ph[i] * 3.1415926535897932384626433832795;
                real = amp * SPECTRAL_COS(phase);
                imag = amp * SPECTRAL_SIN(phase);
                self->inframe[self->incount] = real;

                if (self->incount)
                {
                    self->inframe[self->size - self->incount] = imag;
                }

            }
            else if (self->incount == self->hsize)
            {
                self->inframe[self->incount] = self->inframe[0];
            }

            data = self->outframe[self->incount] * self->window[self->incount] / self->hsize;
            self->base.data[i] = data;
        }

        self->incount++;

        if (self->incount >= self->size)
        {
            self->incount -= self->size;
            asig_fft_inverse(self->inframe, self->outframe, self->size, self->twiddle);
        }
    }

    self->base.postprocess(&self->base);
}

asig_status asig_ifft_matrix_set_window(asig_ifft_matrix *self, asig_window_type window_type)
{
    if (!self || !self->storage)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_window_generate(self->window, (size_t)self->size, window_type);
    if (status == ASIG_OK)
    {
        self->window_type = window_type;
    }

    return status;
}

asig_status asig_ifft_matrix_set_inputs(
    asig_ifft_matrix *self,
    const asig_matrix *matrix,
    const asig_stream *index,
    const asig_stream *phase
)
{
    if (!self || !self->base.data || !asig_matrix_is_valid(matrix) ||
        !asig_stream_is_valid(index, self->base.bufsize) || !asig_stream_is_valid(phase, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->matrix = matrix;
    self->index = index;
    self->phase = phase;

    return ASIG_OK;
}

void asig_ifft_matrix_destroy(asig_ifft_matrix *self)
{
    if (!self)
    {
        return;
    }

    if (self->storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->storage);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}
