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

#include "fft.h"

#include <string.h>

static void fft_callback(void *object)
{
    asig_fft_process(object);
}

asig_status asig_fft_set_size(asig_fft *self, int size, int hopsize)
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

    memset(self->base.samples, 0, 3 * (size_t)self->base.bufsize * sizeof(*self->base.samples));
    if (previous)
    {
        self->base.allocator.free(self->base.allocator.context, previous);
    }

    return ASIG_OK;
}

asig_status asig_fft_init(
    asig_fft *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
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
        !asig_stream_is_valid(input, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_multi_output_init(
        &self->base,
        sample_rate,
        frames,
        3,
        &selected,
        fft_callback,
        self
    );
    if (status != ASIG_OK)
    {
        return status;
    }

    self->window_type = window_type;

    status = asig_fft_set_size(self, size, hopsize);
    if (status != ASIG_OK)
    {
        asig_fft_destroy(self);
        return status;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_fft_init_from_server(
    asig_fft *self,
    const asig_server *server,
    const asig_stream *input,
    int size,
    int hopsize,
    asig_window_type window_type,
    const asig_allocator *allocator
)
{
    return asig_fft_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        size,
        hopsize,
        window_type,
        allocator
    );
}

void asig_fft_process(asig_fft *self)
{
    int i, incount;
    const asig_sample *in = self->input->data;

    incount = self->incount;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (incount >= 0)
        {
            self->inframe[incount] = in[i] * self->window[incount];

            if (incount < self->hsize)
            {
                self->base.samples[i] = self->outframe[incount];

                if (incount)
                {
                    self->base.samples[i + self->base.bufsize] = self->outframe[self->size - incount];
                }
                else
                {
                    self->base.samples[i + self->base.bufsize] = 0.0;
                }
            }
            else if (incount == self->hsize)
            {
                self->base.samples[i] = self->outframe[incount];
            }
            else
            {
                self->base.samples[i] = self->base.samples[i + self->base.bufsize] = 0.0;
            }

            self->base.samples[i + self->base.bufsize * 2] = (asig_sample)incount;
        }

        incount++;

        if (incount >= self->size)
        {
            incount -= self->size;
            asig_fft_forward(self->inframe, self->outframe, self->size, self->twiddle);
        }
    }

    self->incount = incount;
}

asig_status asig_fft_set_window(asig_fft *self, asig_window_type window_type)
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

asig_status asig_fft_set_inputs(asig_fft *self, const asig_stream *input)
{
    if (!self || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

const asig_stream *asig_fft_get_output(const asig_fft *self, asig_fft_output output)
{
    return self ? asig_multi_output_get_output(&self->base, (size_t)output) : NULL;
}

void asig_fft_destroy(asig_fft *self)
{
    if (!self)
    {
        return;
    }

    if (self->storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->storage);
    }

    asig_multi_output_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}
