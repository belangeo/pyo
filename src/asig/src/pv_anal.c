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

#include "pv_anal.h"

#include <math.h>
#include <string.h>

/* Phase constants preserve the original double-valued expressions. */
#define PV_PI 3.14159265358979323846
#define PV_TWOPI (2 * PV_PI)

/* Select trigonometric operations at sample precision. */
#ifdef ASIG_USE_DOUBLE
#define PV_SQRT sqrt
#define PV_ATAN2 atan2
#define PV_COS cos
#define PV_SIN sin
#else
#define PV_SQRT sqrtf
#define PV_ATAN2 atan2f
#define PV_COS cosf
#define PV_SIN sinf
#endif // ASIG_USE_DOUBLE

static void anal_callback(void *object)
{
    asig_pv_anal_process(object);
}

asig_status asig_pv_anal_set_size(asig_pv_anal *self, int size, int overlaps)
{
    if (!self || !asig_allocator_is_valid(&self->base.allocator) ||
        !asig_pv_stream_size_is_valid(self->base.bufsize, size, overlaps))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    int hsize = size / 2, hopsize = size / overlaps;
    size_t n8 = (size_t)size / 8;
    size_t count = (size_t)size * 4 + (size_t)hsize * 3 + n8 * 4;

    asig_sample *storage = self->base.allocator.alloc(self->base.allocator.context, count * sizeof(*storage));
    if (!storage)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memset(storage, 0, count * sizeof(*storage));
    asig_sample *twiddle[4];
    for (int row = 0; row < 4; row++)
    {
        twiddle[row] = storage + count - n8 * 4 + (size_t)row * n8;
    }

    asig_fft_compute_twiddle(twiddle, size);
    asig_window_generate(storage + (size_t)size * 2, (size_t)size, self->window_type);

    asig_status status = asig_pv_object_resize(&self->base, size, overlaps);
    if (status != ASIG_OK)
    {
        self->base.allocator.free(self->base.allocator.context, storage);
        return status;
    }

    if (self->storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->storage);
    }

    self->storage = storage;
    self->inframe = storage;
    self->outframe = storage + size;
    self->window = storage + (size_t)size * 2;
    memcpy(self->twiddle, twiddle, sizeof(twiddle));
    self->size = size;
    self->overlaps = overlaps;
    self->hsize = hsize;
    self->hopsize = hopsize;
    self->input_latency = size - hopsize;
    self->overcount = 0;
    self->input_buffer = storage + (size_t)size * 3;
    self->real = storage + (size_t)size * 4;
    self->imag = self->real + hsize;
    self->last_phase = self->imag + hsize;
    self->incount = self->input_latency;
    self->factor = (asig_sample)(self->base.sr / (self->hopsize * PV_TWOPI));
    self->scale = (asig_sample)(PV_TWOPI * self->hopsize / self->size);

    return ASIG_OK;
}

asig_status asig_pv_anal_init(
    asig_pv_anal *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int size,
    int overlaps,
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
    self->window_type = window_type;

    if (!asig_stream_is_valid(input, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_pv_object_init(
        &self->base,
        sample_rate,
        frames,
        size,
        overlaps,
        &selected,
        anal_callback,
        self
    );

    if (status != ASIG_OK)
    {
        return status;
    }

    status = asig_pv_anal_set_size(self, size, overlaps);
    if (status != ASIG_OK)
    {
        asig_pv_anal_destroy(self);
        return status;
    }

    self->input = input;
    return ASIG_OK;
}

asig_status asig_pv_anal_init_from_server(
    asig_pv_anal *self,
    const asig_server *server,
    const asig_stream *input,
    int size,
    int overlaps,
    asig_window_type window_type,
    const asig_allocator *allocator
)
{
    return asig_pv_anal_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        size,
        overlaps,
        window_type,
        allocator
    );
}

asig_status asig_pv_anal_process(asig_pv_anal *self)
{
    if (!self || !self->storage || !asig_stream_is_valid(self->input, self->base.bufsize))
    {
        if (self)
        {
            self->base.pv.valid = 0;
        }

        return ASIG_INVALID_ARGUMENT;
    }

    int i, k, mod;
    asig_sample real, imag, mag, phase, tmp;
    asig_sample *in = self->input->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->input_buffer[self->incount] = in[i];
        self->base.pv.count[i] = self->incount;
        self->incount++;

        if (self->incount >= self->size)
        {
            self->incount = self->input_latency;
            mod = self->hopsize * self->overcount;

            for (k = 0; k < self->size; k++)
            {
                self->inframe[(k + mod) % self->size] = self->input_buffer[k] * self->window[k];
            }

            asig_fft_forward(self->inframe, self->outframe, self->size, self->twiddle);
            self->real[0] = self->outframe[0];
            self->imag[0] = 0.0;

            for (k = 1; k < self->hsize; k++)
            {
                self->real[k] = self->outframe[k];
                self->imag[k] = self->outframe[self->size - k];
            }

            for (k = 0; k < self->hsize; k++)
            {
                real = self->real[k];
                imag = self->imag[k];
                mag = PV_SQRT(real * real + imag * imag);
                phase = PV_ATAN2(imag, real);
                tmp = phase - self->last_phase[k];
                self->last_phase[k] = phase;

                while (tmp > PV_PI)
                {
                    tmp = (asig_sample)(tmp - PV_TWOPI);
                }

                while (tmp < -PV_PI)
                {
                    tmp = (asig_sample)(tmp + PV_TWOPI);
                }

                self->base.pv.magn[self->overcount][k] = mag;
                self->base.pv.freq[self->overcount][k] = (tmp + k * self->scale) * self->factor;
            }

            if (self->on_frame)
            {
                self->on_frame(
                    self->object,
                    self->base.pv.magn[self->overcount],
                    self->base.pv.freq[self->overcount],
                    self->hsize,
                    i
                );
            }

            for (k = 0; k < self->input_latency; k++)
            {
                self->input_buffer[k] = self->input_buffer[k + self->hopsize];
            }

            self->overcount++;

            if (self->overcount >= self->overlaps)
            {
                self->overcount = 0;
            }
        }
    }

    self->base.pv.valid = 1;

    return ASIG_OK;
}

asig_status asig_pv_anal_set_input(asig_pv_anal *self, const asig_stream *input)
{
    if (!self || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

void asig_pv_anal_set_frame_hook(asig_pv_anal *self, asig_pv_frame_fn on_frame, void *object)
{
    self->on_frame = on_frame;
    self->object = object;
}

asig_status asig_pv_anal_set_window(asig_pv_anal *self, asig_window_type window_type)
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

void asig_pv_anal_destroy(asig_pv_anal *self)
{
    if (!self)
    {
        return;
    }

    if (self->storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->storage);
    }

    asig_pv_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}
