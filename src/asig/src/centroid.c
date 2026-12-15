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

#include "centroid.h"
#include "fft_kernel.h"
#include "window.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Match the original sample-precision math operations. */
#ifdef ASIG_USE_DOUBLE
#define CENTROID_SQRT sqrt
#else
#define CENTROID_SQRT sqrtf
#endif // ASIG_USE_DOUBLE

static void centroid_callback(void *object)
{
    asig_centroid_process(object);
}

asig_status asig_centroid_init(
    asig_centroid *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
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
    if (!asig_allocator_is_valid(&selected) || !asig_stream_is_valid(input, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (size < frames)
    {
        size = frames;
    }

    int normalized = 2;
    while (normalized < size)
    {
        if (normalized > INT_MAX / 2)
        {
            return ASIG_INVALID_ARGUMENT;
        }

        normalized *= 2;
    }

    size = normalized;
    if (!asig_fft_size_is_valid(size) || (size_t)size > SIZE_MAX / (6 * sizeof(asig_sample)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, centroid_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input = input;
    self->size = size;
    self->hsize = size / 2;
    self->incount = self->hsize;
    size_t row = size / 8 ? (size_t)size / 8 : 1;
    size_t count = (size_t)size * 4 + row * 4;
    self->storage = selected.alloc(selected.context, count * sizeof(asig_sample));
    if (!self->storage)
    {
        asig_centroid_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->storage, 0, count * sizeof(asig_sample));
    self->inframe = self->storage;
    self->outframe = self->inframe + size;
    self->input_buffer = self->outframe + size;
    self->window = self->input_buffer + size;
    for (int i = 0; i < 4; i++)
    {
        self->twiddle[i] = self->window + size + (size_t)i * row;
    }

    asig_fft_compute_twiddle(self->twiddle, size);
    asig_window_generate(self->window, size, ASIG_WINDOW_HANN);

    return ASIG_OK;
}

asig_status asig_centroid_init_from_server(
    asig_centroid *self,
    const asig_server *server,
    const asig_stream *input,
    int size,
    const asig_allocator *allocator
)
{
    return asig_centroid_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        size,
        allocator
    );
}

void asig_centroid_destroy(asig_centroid *self)
{
    if (!self)
    {
        return;
    }

    asig_allocator allocator = self->base.allocator;
    if (self->storage)
    {
        allocator.free(allocator.context, self->storage);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_centroid_set_input(asig_centroid *self, const asig_stream *input)
{
    if (!self || !asig_stream_is_valid(input, self->base.bufsize) || input->data == self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

void asig_centroid_process(asig_centroid *self)
{
    int i;
    asig_sample re, im, tmp, sum1, sum2;
    const asig_sample *in = self->input->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->input_buffer[self->incount] = in[i];
        self->base.data[i] = self->centroid;

        self->incount++;

        if (self->incount == self->size)
        {
            self->incount = self->hsize;

            for (i = 0; i < self->size; i++)
            {
                self->inframe[i] = self->input_buffer[i] * self->window[i];
            }

            asig_fft_forward(self->inframe, self->outframe, self->size, self->twiddle);
            sum1 = sum2 = 0.0;

            for (i = 1; i < self->hsize; i++)
            {
                re = self->outframe[i];
                im = self->outframe[self->size - i];
                tmp = CENTROID_SQRT(re * re + im * im);
                sum1 += tmp * i;
                sum2 += tmp;
            }

            if (sum2 < 0.000000001)
            {
                tmp = 0.0;
            }
            else
            {
                tmp = sum1 / sum2;
            }

            self->centroid += tmp * self->base.sr / self->size;
            self->centroid *= 0.5;

            for (i = 0; i < self->hsize; i++)
            {
                self->input_buffer[i] = self->input_buffer[i + self->hsize];
            }
        }
    }

    self->base.postprocess(&self->base);
}
