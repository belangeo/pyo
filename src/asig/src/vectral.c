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

#include "vectral.h"

#include <math.h>
#include <string.h>

/* Precision-selected spectral power. */
#ifdef ASIG_USE_DOUBLE
#define SPECTRAL_POW pow
#else
#define SPECTRAL_POW powf
#endif // ASIG_USE_DOUBLE

static void process_callback(void *object)
{
    asig_vectral_process(object);
}

asig_status asig_vectral_set_frame_size(asig_vectral *self, int frame_size)
{
    if (!self || !self->base.outputs || !asig_fft_size_is_valid(frame_size) || frame_size < self->overlaps ||
        (size_t)frame_size > SIZE_MAX / sizeof(asig_sample) / (size_t)self->overlaps)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    size_t bytes = (size_t)frame_size * self->overlaps * sizeof(asig_sample);
    asig_sample *history = self->base.allocator.alloc(self->base.allocator.context, bytes);
    if (!history)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memset(history, 0, bytes);
    if (self->history)
    {
        self->base.allocator.free(self->base.allocator.context, self->history);
    }

    self->history = history;
    self->frame_size = frame_size;
    self->hopsize = frame_size / self->overlaps;
    self->count = 0;

    return ASIG_OK;
}

asig_status asig_vectral_set_inputs(asig_vectral *self, const asig_stream *const *inputs)
{
    if (!self || !self->inputs || !inputs)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (int j = 0; j < self->overlaps; j++)
    {
        if (!asig_stream_is_valid(inputs[j], self->base.bufsize))
        {
            return ASIG_INVALID_ARGUMENT;
        }
    }

    memcpy(self->inputs, inputs, (size_t)self->overlaps * sizeof(*inputs));

    return ASIG_OK;
}

asig_status asig_vectral_init(
    asig_vectral *self,
    double sample_rate,
    int frames,
    const asig_stream *const *inputs,
    int frame_size,
    int overlaps,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!inputs || overlaps <= 0 || !asig_fft_size_is_valid(frame_size) || frame_size < overlaps ||
        (size_t)overlaps > SIZE_MAX / sizeof(*inputs))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (int j = 0; j < overlaps; j++)
    {
        if (!asig_stream_is_valid(inputs[j], frames))
        {
            return ASIG_INVALID_ARGUMENT;
        }
    }

    asig_status status = asig_multi_output_init(
        &self->base,
        sample_rate,
        frames,
        (size_t)overlaps,
        &selected,
        process_callback,
        self
    );
    if (status != ASIG_OK)
    {
        return status;
    }

    self->overlaps = overlaps;
    self->inputs = selected.alloc(selected.context, (size_t)overlaps * sizeof(*inputs));
    self->input_buffer = selected.alloc(selected.context, (size_t)overlaps * frames * sizeof(asig_sample));
    if (!self->inputs || !self->input_buffer)
    {
        asig_vectral_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    status = asig_vectral_set_frame_size(self, frame_size);
    if (status != ASIG_OK)
    {
        asig_vectral_destroy(self);

        return status;
    }

    asig_vectral_set_inputs(self, inputs);
    self->up = 1.0;
    self->down = 0.7;
    self->damp = 0.9;

    return ASIG_OK;
}

void asig_vectral_process(asig_vectral *self)
{
    int i, j, halfSize;
    asig_sample curMag, lastMag, diff, slope, up, down, damp;

    halfSize = self->frame_size / 2;

    up = self->up_source ? self->up_source->data[0] : self->up;

    if (up < 0.001)
    {
        up = 0.001;
    }
    else if (up > 1.0)
    {
        up = 1.0;
    }

    up = SPECTRAL_POW(up, 4.0);

    down = self->down_source ? self->down_source->data[0] : self->down;

    if (down < 0.001)
    {
        down = 0.001;
    }
    else if (down > 1.0)
    {
        down = 1.0;
    }

    down = SPECTRAL_POW(down, 4.0);

    damp = self->damp_source ? self->damp_source->data[0] : self->damp;

    if (damp < 0.)
    {
        damp = 0.;
    }
    else if (damp > 1.0)
    {
        damp = 1.0;
    }

    damp = damp * 0.1 + 0.9;

    for (j = 0; j < self->overlaps; j++)
    {
        memcpy(
            self->input_buffer + (size_t)j * self->base.bufsize,
            self->inputs[j]->data,
            (size_t)self->base.bufsize * sizeof(asig_sample)
        );
    }

    /* Limit each tile to one hop so every history dependency precedes the tile. */
    int offset = 0;

    while (offset < self->base.bufsize)
    {
        int where = self->count - self->hopsize;

        if (where < 0)
        {
            where += self->frame_size;
        }

        int length = self->base.bufsize - offset;

        if (length > self->hopsize)
        {
            length = self->hopsize;
        }

        if (length > self->frame_size - self->count)
        {
            length = self->frame_size - self->count;
        }

        if (length > self->frame_size - where)
        {
            length = self->frame_size - where;
        }

        for (j = 0; j < self->overlaps; j++)
        {
            int which = j ? j - 1 : self->overlaps - 1;
            const asig_sample *input = self->input_buffer + (size_t)j * self->base.bufsize + offset;
            const asig_sample *previous = self->history + (size_t)which * self->frame_size + where;
            asig_sample *current = self->history + (size_t)j * self->frame_size + self->count;
            asig_sample *output = self->base.outputs[j].data + offset;
            int bin = self->count - self->hopsize * j;

            if (bin < 0)
            {
                bin += self->frame_size;
            }

            for (i = 0; i < length; i++)
            {
                slope = SPECTRAL_POW(damp, (asig_sample)((bin + i) % halfSize));
                curMag = input[i] * slope;
                lastMag = previous[i];
                diff = curMag - lastMag;

                if (diff < 0.0)
                {
                    curMag = curMag * down + lastMag * (1.0 - down);
                }
                else if (diff >= 0.0)
                {
                    curMag = curMag * up + lastMag * (1.0 - up);
                }

                current[i] = curMag;
                output[i] = curMag;
            }
        }

        self->count += length;

        if (self->count >= self->frame_size)
        {
            self->count = 0;
        }

        offset += length;
    }
}

void asig_vectral_destroy(asig_vectral *self)
{
    if (!self)
    {
        return;
    }

    if (self->history)
    {
        self->base.allocator.free(self->base.allocator.context, self->history);
    }

    if (self->input_buffer)
    {
        self->base.allocator.free(self->base.allocator.context, self->input_buffer);
    }

    if (self->inputs)
    {
        self->base.allocator.free(self->base.allocator.context, self->inputs);
    }

    asig_multi_output_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_vectral_set_up(asig_vectral *self, double value, const asig_stream *source)
{
    if (!self || !self->base.outputs || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->up = (asig_sample)value;
    self->up_source = source;

    return ASIG_OK;
}

asig_status asig_vectral_set_down(asig_vectral *self, double value, const asig_stream *source)
{
    if (!self || !self->base.outputs || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->down = (asig_sample)value;
    self->down_source = source;

    return ASIG_OK;
}

asig_status asig_vectral_set_damp(asig_vectral *self, double value, const asig_stream *source)
{
    if (!self || !self->base.outputs || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->damp = (asig_sample)value;
    self->damp_source = source;

    return ASIG_OK;
}
