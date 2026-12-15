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

#include "cvl_verb.h"

#include <limits.h>
#include <string.h>

/* Scalar and audio-rate balance kernels selected by the control setter. */
static void cvl_verb_process_i(asig_cvl_verb *self);
static void cvl_verb_process_a(asig_cvl_verb *self);

static void process_callback(void *object)
{
    asig_cvl_verb_process(object);
}

asig_status asig_cvl_verb_init(
    asig_cvl_verb *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_sample *impulse,
    size_t impulse_frames,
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
    if (!impulse || !impulse_frames || size < frames || size < 2 || size > INT_MAX / 2 ||
        !asig_fft_size_is_valid(size * 2) || !asig_stream_is_valid(input, frames) ||
        impulse_frames > (size_t)INT_MAX - (size_t)size)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    size_t partitions = (impulse_frames + (size_t)size - 1) / (size_t)size;
    size_t twiddle_count = size * 2 / 8 > 0 ? size * 2 / 8 : 1;
    if (partitions > SIZE_MAX / sizeof(asig_sample *) / 4 ||
        (size_t)size > SIZE_MAX / sizeof(asig_sample) / (12 + partitions * 4))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    size_t count = (size_t)size * (10 + partitions * 4) + twiddle_count * 4;
    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->storage = selected.alloc(selected.context, count * sizeof(asig_sample));
    self->partitions = selected.alloc(selected.context, partitions * 4 * sizeof(asig_sample *));
    if (!self->storage || !self->partitions)
    {
        asig_cvl_verb_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->storage, 0, count * sizeof(asig_sample));
    self->input = input;
    self->bal = 0.25;
    self->process = cvl_verb_process_i;
    self->size = size;
    self->size2 = size * 2;
    self->num_iter = (int)partitions;
    self->inframe = self->storage;
    self->outframe = self->inframe + self->size2;
    self->last_half_frame = self->outframe + self->size2;
    self->input_buffer = self->last_half_frame + size;
    self->output_buffer = self->input_buffer + size;
    self->real = self->output_buffer + self->size2;
    self->imag = self->real + size;
    asig_sample *next = self->imag + size;
    for (int row = 0; row < 4; row++)
    {
        self->twiddle[row] = next;
        next += twiddle_count;
    }

    self->impulse_real = self->partitions;
    self->impulse_imag = self->impulse_real + partitions;
    self->accum_real = self->impulse_imag + partitions;
    self->accum_imag = self->accum_real + partitions;
    for (size_t row = 0; row < partitions * 4; row++)
    {
        self->partitions[row] = next;
        next += size;
    }

    asig_fft_compute_twiddle(self->twiddle, self->size2);
    for (int j = 0; j < self->num_iter; j++)
    {
        memset(self->inframe, 0, (size_t)self->size2 * sizeof(asig_sample));
        size_t offset = (size_t)j * size;
        size_t length = impulse_frames - offset;
        if (length > (size_t)size)
        {
            length = (size_t)size;
        }

        memcpy(self->inframe, impulse + offset, length * sizeof(asig_sample));
        asig_fft_forward(self->inframe, self->outframe, self->size2, self->twiddle);
        self->impulse_real[j][0] = self->outframe[0];
        self->impulse_imag[j][0] = 0.0;
        for (int i = 1; i < size; i++)
        {
            self->impulse_real[j][i] = self->outframe[i];
            self->impulse_imag[j][i] = self->outframe[self->size2 - i];
        }
    }

    memset(self->inframe, 0, (size_t)self->size2 * sizeof(asig_sample));
    memset(self->outframe, 0, (size_t)self->size2 * sizeof(asig_sample));

    return ASIG_OK;
}

static void cvl_verb_process_i(asig_cvl_verb *self)
{
    int i, j, k;
    asig_sample gdry;
    const asig_sample *in = self->input->data;
    asig_sample bal = self->bal;

    if (bal < 0)
    {
        bal = 0.0;
    }
    else if (bal > 1)
    {
        bal = 1.0;
    }

    gdry = 1.0 - bal;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->input_buffer[self->incount] = in[i];
        self->base.data[i] = (self->output_buffer[self->incount] * 100 * bal) + (in[i] * gdry);

        self->incount++;

        if (self->incount == self->size)
        {
            self->incount = 0;

            k = self->current_iter - 1;

            if (k < 0)
            {
                k += self->num_iter;
            }

            for (i = 0; i < self->size; i++)
            {
                self->accum_real[k][i] = self->accum_imag[k][i] = 0.0;
                self->inframe[i] = self->last_half_frame[i];
                self->inframe[i + self->size] = self->last_half_frame[i] = self->input_buffer[i];
            }

            asig_fft_forward(self->inframe, self->outframe, self->size2, self->twiddle);
            self->real[0] = self->outframe[0];
            self->imag[0] = 0.0;

            for (i = 1; i < self->size; i++)
            {
                self->real[i] = self->outframe[i];
                self->imag[i] = self->outframe[self->size2 - i];
            }

            for (j = 0; j < self->num_iter; j++)
            {
                k = self->current_iter + j;

                if (k >= self->num_iter)
                {
                    k -= self->num_iter;
                }

                for (i = 0; i < self->size; i++)
                {
                    self->accum_real[k][i] += self->real[i] * self->impulse_real[j][i] - self->imag[i] * self->impulse_imag[j][i];
                    self->accum_imag[k][i] += self->real[i] * self->impulse_imag[j][i] + self->imag[i] * self->impulse_real[j][i];
                }
            }

            self->inframe[0] = self->accum_real[self->current_iter][0];
            self->inframe[self->size] = 0.0;

            for (i = 1; i < self->size; i++)
            {
                self->inframe[i] = self->accum_real[self->current_iter][i];
                self->inframe[self->size2 - i] = self->accum_imag[self->current_iter][i];
            }

            asig_fft_inverse(self->inframe, self->outframe, self->size2, self->twiddle);

            for (i = 0; i < self->size; i++)
            {
                self->output_buffer[i] = self->outframe[i + self->size];
            }

            self->current_iter++;

            if (self->current_iter == self->num_iter)
            {
                self->current_iter = 0;
            }

        }
    }
}

static void cvl_verb_process_a(asig_cvl_verb *self)
{
    int i, j, k;
    asig_sample gwet, gdry;
    const asig_sample *in = self->input->data;
    const asig_sample *bal = self->bal_source->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        gwet = bal[i];

        if (gwet < 0)
        {
            gwet = 0.0;
        }
        else if (gwet > 1)
        {
            gwet = 1.0;
        }

        gdry = 1.0 - gwet;
        self->input_buffer[self->incount] = in[i];
        self->base.data[i] = (self->output_buffer[self->incount] * 100 * gwet) + in[i] * gdry;

        self->incount++;

        if (self->incount == self->size)
        {
            self->incount = 0;

            k = self->current_iter - 1;

            if (k < 0)
            {
                k += self->num_iter;
            }

            for (i = 0; i < self->size; i++)
            {
                self->accum_real[k][i] = self->accum_imag[k][i] = 0.0;
                self->inframe[i] = self->last_half_frame[i];
                self->inframe[i + self->size] = self->last_half_frame[i] = self->input_buffer[i];
            }

            asig_fft_forward(self->inframe, self->outframe, self->size2, self->twiddle);
            self->real[0] = self->outframe[0];
            self->imag[0] = 0.0;

            for (i = 1; i < self->size; i++)
            {
                self->real[i] = self->outframe[i];
                self->imag[i] = self->outframe[self->size2 - i];
            }

            for (j = 0; j < self->num_iter; j++)
            {
                k = self->current_iter + j;

                if (k >= self->num_iter)
                {
                    k -= self->num_iter;
                }

                for (i = 0; i < self->size; i++)
                {
                    self->accum_real[k][i] += self->real[i] * self->impulse_real[j][i] - self->imag[i] * self->impulse_imag[j][i];
                    self->accum_imag[k][i] += self->real[i] * self->impulse_imag[j][i] + self->imag[i] * self->impulse_real[j][i];
                }
            }

            self->inframe[0] = self->accum_real[self->current_iter][0];
            self->inframe[self->size] = 0.0;

            for (i = 1; i < self->size; i++)
            {
                self->inframe[i] = self->accum_real[self->current_iter][i];
                self->inframe[self->size2 - i] = self->accum_imag[self->current_iter][i];
            }

            asig_fft_inverse(self->inframe, self->outframe, self->size2, self->twiddle);

            for (i = 0; i < self->size; i++)
            {
                self->output_buffer[i] = self->outframe[i + self->size];
            }

            self->current_iter++;

            if (self->current_iter == self->num_iter)
            {
                self->current_iter = 0;
            }

        }
    }
}

void asig_cvl_verb_process(asig_cvl_verb *self)
{
    self->process(self);

    self->base.postprocess(&self->base);
}

asig_status asig_cvl_verb_set_input(asig_cvl_verb *self, const asig_stream *input)
{
    if (!self || !self->storage || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_cvl_verb_set_bal(asig_cvl_verb *self, double value, const asig_stream *source)
{
    if (!self || !self->storage || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->bal = (asig_sample)value;
    self->bal_source = source;
    self->process = source ? cvl_verb_process_a : cvl_verb_process_i;

    return ASIG_OK;
}

void asig_cvl_verb_destroy(asig_cvl_verb *self)
{
    if (!self)
    {
        return;
    }

    if (self->storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->storage);
    }

    if (self->partitions)
    {
        self->base.allocator.free(self->base.allocator.context, self->partitions);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}
