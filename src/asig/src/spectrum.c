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

#include "spectrum.h"

#include <math.h>
#include <string.h>

/* Precision-selected magnitude operation. */
#ifdef ASIG_USE_DOUBLE
#define SPECTRAL_SQRT sqrt
#else
#define SPECTRAL_SQRT sqrtf
#endif // ASIG_USE_DOUBLE

static void process_callback(void *object)
{
    asig_spectrum_process(object);
}

asig_status asig_spectrum_set_size(asig_spectrum *self, int size)
{
    if (!self || !self->base.data || !asig_fft_size_is_valid(size) ||
        (size_t)size > (SIZE_MAX / sizeof(asig_sample) - 10) / 6)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    int twiddle_count = size / 8 > 0 ? size / 8 : 1;
    size_t count = (size_t)size * 4 + (size_t)(size / 2) * 3 + 6 + (size_t)twiddle_count * 4;
    asig_sample *storage = self->base.allocator.alloc(self->base.allocator.context, count * sizeof(*storage));
    if (!storage)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memset(storage, 0, count * sizeof(*storage));
    if (self->storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->storage);
    }

    self->storage = storage;
    self->input_buffer = storage;
    self->inframe = storage + size;
    self->outframe = storage + (size_t)size * 2;
    self->window = storage + (size_t)size * 3;
    self->magnitude = storage + (size_t)size * 4;
    self->last_magnitude = self->magnitude + size / 2;
    self->tmpmag = self->last_magnitude + size / 2;
    for (int row = 0; row < 4; row++)
    {
        self->twiddle[row] = self->tmpmag + size / 2 + 6 + (size_t)row * twiddle_count;
    }

    self->size = size;
    self->hsize = size / 2;
    self->incount = self->hsize;
    asig_fft_compute_twiddle(self->twiddle, size);
    asig_window_generate(self->window, (size_t)size, self->window_type);

    return ASIG_OK;
}

asig_status asig_spectrum_init(
    asig_spectrum *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int size,
    asig_window_type window_type,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_stream_is_valid(input, frames) || !asig_fft_size_is_valid(size))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input = input;
    self->window_type = window_type;
    status = asig_spectrum_set_size(self, size);
    if (status != ASIG_OK)
    {
        asig_spectrum_destroy(self);
    }

    return status;
}

void asig_spectrum_process(asig_spectrum *self)
{
    int j = 0, impos = 0;
    asig_sample tmp = 0.0;
    const asig_sample *in = self->input->data;

    /* Copy up to each transform boundary, including multiple frames within a block. */
    int offset = 0;

    while (offset < self->base.bufsize)
    {
        int length = self->size - self->incount;

        if (length > self->base.bufsize - offset)
        {
            length = self->base.bufsize - offset;
        }

        memcpy(self->input_buffer + self->incount, in + offset, (size_t)length * sizeof(*in));
        self->incount += length;
        offset += length;

        if (self->incount == self->size)
        {
            for (j = 0; j < self->size; j++)
            {
                self->inframe[j] = self->input_buffer[j] * self->window[j];
            }

            self->incount = self->hsize;
            asig_fft_forward(self->inframe, self->outframe, self->size, self->twiddle);
            self->tmpmag[0] = self->tmpmag[1] = self->tmpmag[2] = 0.0;
            self->tmpmag[self->hsize] = self->tmpmag[self->hsize + 1] = self->tmpmag[self->hsize + 2] = 0.0;
            self->tmpmag[3] = SPECTRAL_SQRT(self->outframe[0] * self->outframe[0]);

            for (j = 1; j < self->hsize; j++)
            {
                impos = self->size - j;
                tmp = SPECTRAL_SQRT(
                    self->outframe[j] * self->outframe[j] + self->outframe[impos] * self->outframe[impos]
                ) * 2;
                self->tmpmag[j + 3] = self->last_magnitude[j] = tmp + self->last_magnitude[j] * 0.5;
            }

            for (j = 0; j < self->hsize; j++)
            {
                tmp =   (self->tmpmag[j] + self->tmpmag[j + 6]) * 0.05 +
                        (self->tmpmag[j + 1] + self->tmpmag[j + 5]) * 0.15 +
                        (self->tmpmag[j + 2] + self->tmpmag[j + 4]) * 0.3 +
                        self->tmpmag[j + 3] * 0.5;
                self->magnitude[j] = tmp;
                self->input_buffer[j] = self->input_buffer[j + self->hsize];
            }
        }
    }
}

asig_sample asig_spectrum_get_magnitude(const asig_spectrum *self, asig_sample pos)
{
    if (!isfinite(pos))
    {
        return 0;
    }

    int index;
    asig_sample frac;

    if (pos <= 0.0)
    {
        return self->magnitude[0];
    }
    else if (pos >= self->hsize - 1)
    {
        return self->magnitude[self->hsize - 1];
    }

    index = (int)pos;
    frac = pos - index;

    return self->magnitude[index] + (self->magnitude[index + 1] - self->magnitude[index]) * frac;
}

asig_status asig_spectrum_set_window(asig_spectrum *self, asig_window_type window_type)
{
    if (!self || !self->storage)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->window_type = window_type;

    return asig_window_generate(self->window, (size_t)self->size, window_type);
}

asig_status asig_spectrum_set_input(asig_spectrum *self, const asig_stream *input)
{
    if (!self || !self->storage || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

void asig_spectrum_destroy(asig_spectrum *self)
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
