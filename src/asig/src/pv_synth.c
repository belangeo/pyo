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

#include "pv_synth.h"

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

static void synth_callback(void *object)
{
    asig_pv_synth_process(object);
}

/* A failed update of the current source invalidates this block without discarding prepared storage. */
static asig_status synth_prepare_failure(asig_pv_synth *self, const asig_pv_stream *input, asig_status status)
{
    if (self && self->input == input)
    {
        if (self->base.data)
        {
            memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(*self->base.data));
        }
    }

    return status;
}

asig_status asig_pv_synth_prepare_input(asig_pv_synth *self, const asig_pv_stream *input)
{
    if (!self || !asig_pv_stream_is_valid(input, self->base.sr, self->base.bufsize))
    {
        return synth_prepare_failure(self, input, ASIG_INVALID_ARGUMENT);
    }

    int size = input->size, overlaps = input->overlaps;
    if (self->storage && self->size == size && self->overlaps == overlaps)
    {
        self->input = input;
        return ASIG_OK;
    }

    int hsize = size / 2, hopsize = size / overlaps;
    size_t n8 = (size_t)size / 8;
    size_t count = (size_t)size * 5 + (size_t)hopsize + (size_t)hsize * 3 + n8 * 4;

    asig_sample *storage = self->base.allocator.alloc(self->base.allocator.context, count * sizeof(*storage));
    if (!storage)
    {
        return synth_prepare_failure(self, input, ASIG_OUT_OF_MEMORY);
    }

    memset(storage, 0, count * sizeof(*storage));

    asig_sample *twiddle[4];
    for (int row = 0; row < 4; row++)
    {
        twiddle[row] = storage + count - n8 * 4 + (size_t)row * n8;
    }

    asig_fft_compute_twiddle(twiddle, size);
    asig_window_generate(storage + (size_t)size * 2, (size_t)size, self->window_type);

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
    self->output_buffer = storage + (size_t)size * 3;
    self->output_accum = storage + (size_t)size * 4;
    self->real = self->output_accum + size + hopsize;
    self->imag = self->real + hsize;
    self->sum_phase = self->imag + hsize;
    self->ampscl = (asig_sample)(1.0 / PV_SQRT((asig_sample)self->overlaps));
    self->factor = (asig_sample)(self->hopsize * PV_TWOPI / self->base.sr);
    self->scale = (asig_sample)(self->base.sr / self->size);
    self->input = input;

    return ASIG_OK;
}

asig_status asig_pv_synth_init(
    asig_pv_synth *self,
    double sample_rate,
    int frames,
    const asig_pv_stream *input,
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

    if (!asig_pv_stream_is_valid(input, sample_rate, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, synth_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    status = asig_pv_synth_prepare_input(self, input);
    if (status != ASIG_OK)
    {
        asig_pv_synth_destroy(self);
        return status;
    }

    return ASIG_OK;
}

asig_status asig_pv_synth_init_from_server(
    asig_pv_synth *self,
    const asig_server *server,
    const asig_pv_stream *input,
    asig_window_type window_type,
    const asig_allocator *allocator
)
{
    return asig_pv_synth_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        window_type,
        allocator
    );
}

asig_status asig_pv_synth_process(asig_pv_synth *self)
{
    if (!self || !self->storage || !asig_pv_stream_is_valid(
        self->input,
        self->base.sr,
        self->base.bufsize
    ) || self->size != self->input->size || self->overlaps != self->input->overlaps)
    {
        if (self && self->base.data)
        {
            memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(*self->base.data));
        }

        return ASIG_INVALID_ARGUMENT;
    }

    int i, k, mod;
    asig_sample mag, phase, tmp;
    asig_sample **magn = self->input->magn;
    asig_sample **freq = self->input->freq;
    int *count = self->input->count;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = self->output_buffer[count[i] - self->input_latency];

        if (count[i] >= (self->size - 1))
        {
            for (k = 0; k < self->hsize; k++)
            {
                mag = magn[self->overcount][k];
                tmp = freq[self->overcount][k];
                tmp = (tmp - k * self->scale) * self->factor;
                self->sum_phase[k] += tmp;
                phase = self->sum_phase[k];
                self->real[k] = mag * PV_COS(phase);
                self->imag[k] = mag * PV_SIN(phase);
            }

            self->inframe[0] = self->real[0];
            self->inframe[self->hsize] = 0.0;

            for (k = 1; k < self->hsize; k++)
            {
                self->inframe[k] = self->real[k];
                self->inframe[self->size - k] = self->imag[k];
            }

            asig_fft_inverse(self->inframe, self->outframe, self->size, self->twiddle);
            mod = self->hopsize * self->overcount;

            for (k = 0; k < self->size; k++)
            {
                self->output_accum[k] += self->outframe[(k + mod) % self->size] * self->window[k] * self->ampscl;
            }

            for (k = 0; k < self->hopsize; k++)
            {
                self->output_buffer[k] = self->output_accum[k];
            }

            for (k = 0; k < self->size; k++)
            {
                self->output_accum[k] = self->output_accum[k + self->hopsize];
            }

            self->overcount++;

            if (self->overcount >= self->overlaps)
            {
                self->overcount = 0;
            }
        }
    }

    self->base.postprocess(&self->base);

    return ASIG_OK;
}

asig_status asig_pv_synth_set_window(asig_pv_synth *self, asig_window_type window_type)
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

void asig_pv_synth_destroy(asig_pv_synth *self)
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
