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

#include "frame_delta.h"

#include <math.h>
#include <string.h>

static void process_callback(void *object)
{
    asig_frame_delta_process(object);
}

asig_status asig_frame_delta_set_frame_size(asig_frame_delta *self, int frame_size)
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

asig_status asig_frame_delta_set_inputs(asig_frame_delta *self, const asig_stream *const *inputs)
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

asig_status asig_frame_delta_init(
    asig_frame_delta *self,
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
        asig_frame_delta_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    status = asig_frame_delta_set_frame_size(self, frame_size);
    if (status != ASIG_OK)
    {
        asig_frame_delta_destroy(self);

        return status;
    }

    asig_frame_delta_set_inputs(self, inputs);

    return ASIG_OK;
}

void asig_frame_delta_process(asig_frame_delta *self)
{
    int i, j;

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

            for (i = 0; i < length; i++)
            {
                asig_sample diff = input[i] - previous[i];

                /* Avoid non-progressing subtraction for finite values outside the phase domain. */
                if (isfinite(diff) && fabs(diff) > 1000000.0)
                {
                    diff = fmod(diff, 6.283185307179586476925286766559);
                }

                while (isfinite(diff) && diff < -3.1415926535897932384626433832795)
                {
                    diff += 6.283185307179586476925286766559;
                }

                while (isfinite(diff) && diff > 3.1415926535897932384626433832795)
                {
                    diff -= 6.283185307179586476925286766559;
                }

                current[i] = input[i];
                output[i] = diff;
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

void asig_frame_delta_destroy(asig_frame_delta *self)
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
