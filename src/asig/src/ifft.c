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

#include "ifft.h"

#include <string.h>

static void ifft_callback(void *object)
{
    asig_ifft_process(object);
}

asig_status asig_ifft_set_size(asig_ifft *self, int size, int hopsize)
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

asig_status asig_ifft_init(
    asig_ifft *self,
    double sample_rate,
    int frames,
    const asig_stream *real,
    const asig_stream *imag,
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
        !asig_stream_is_valid(real, frames) || !asig_stream_is_valid(imag, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(
        &self->base,
        sample_rate,
        frames,
        &selected,
        ifft_callback,
        self
    );
    if (status != ASIG_OK)
    {
        return status;
    }

    self->window_type = window_type;
    status = asig_ifft_set_size(self, size, hopsize);
    if (status != ASIG_OK)
    {
        asig_ifft_destroy(self);
        return status;
    }

    self->real = real;
    self->imag = imag;

    return ASIG_OK;
}

asig_status asig_ifft_init_from_server(
    asig_ifft *self,
    const asig_server *server,
    const asig_stream *real,
    const asig_stream *imag,
    int size,
    int hopsize,
    asig_window_type window_type,
    const asig_allocator *allocator
)
{
    return asig_ifft_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        real,
        imag,
        size,
        hopsize,
        window_type,
        allocator
    );
}

void asig_ifft_process(asig_ifft *self)
{
    int i, incount;
    asig_sample data;
    const asig_sample *inreal = self->real->data;
    const asig_sample *inimag = self->imag->data;

    incount = self->incount;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (incount >= 0)
        {
            if (incount < self->hsize)
            {
                self->inframe[incount] = inreal[i];

                if (incount)
                {
                    self->inframe[self->size - incount] = inimag[i];
                }
            }
            else if (incount == self->hsize)
            {
                self->inframe[incount] = inreal[i];
            }

            data = self->outframe[incount] * self->window[incount];
            self->base.data[i] = data;
        }

        incount++;

        if (incount >= self->size)
        {
            incount -= self->size;
            asig_fft_inverse(self->inframe, self->outframe, self->size, self->twiddle);
        }
    }

    self->incount = incount;
    self->base.postprocess(&self->base);
}

asig_status asig_ifft_set_window(asig_ifft *self, asig_window_type window_type)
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

asig_status asig_ifft_set_inputs(asig_ifft *self, const asig_stream *real, const asig_stream *imag)
{
    if (!self || !asig_stream_is_valid(real, self->base.bufsize) || !asig_stream_is_valid(imag, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->real = real;
    self->imag = imag;

    return ASIG_OK;
}

void asig_ifft_destroy(asig_ifft *self)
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
