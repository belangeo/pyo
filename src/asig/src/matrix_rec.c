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

#include "matrix_rec.h"

#include <math.h>
#include <string.h>

static void matrix_rec_callback(void *object)
{
    asig_matrix_rec_process(object);
}

asig_status asig_matrix_rec_init(
    asig_matrix_rec *self,
    double sample_rate,
    int frames,
    asig_matrix *matrix,
    const asig_stream *input,
    asig_sample fade_time,
    size_t delay,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    /* Copy before clearing in case the supplied descriptor belongs to self. */
    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_allocator_is_valid(&selected) || !asig_matrix_is_valid(matrix) ||
        !asig_stream_is_valid(input, frames) || !isfinite(fade_time) || fade_time < 0)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, matrix_rec_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->triggers = selected.alloc(selected.context, (size_t)frames * sizeof(*self->triggers));
    if (!self->triggers)
    {
        asig_matrix_rec_destroy(self);
        return ASIG_OUT_OF_MEMORY;
    }

    self->scratch = selected.alloc(selected.context, (size_t)frames * sizeof(*self->scratch));
    if (!self->scratch)
    {
        asig_matrix_rec_destroy(self);
        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->triggers, 0, (size_t)frames * sizeof(*self->triggers));

    self->matrix = matrix;
    self->input = input;
    self->delay = delay;
    self->fade_time = fade_time;
    size_t size = matrix->width * matrix->height;

    if (self->fade_time * sample_rate > size * 0.5)
    {
        self->fade_time = (asig_sample)(size * 0.5 / sample_rate);
    }

    self->fade_samples = (asig_sample)roundf((float)(self->fade_time * sample_rate + 0.5));
    self->recording_active = 1;

    return ASIG_OK;
}

asig_status asig_matrix_rec_init_from_server(
    asig_matrix_rec *self,
    const asig_server *server,
    asig_matrix *matrix,
    const asig_stream *input,
    asig_sample fade_time,
    size_t delay,
    const asig_allocator *allocator
)
{
    return asig_matrix_rec_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        matrix,
        input,
        fade_time,
        delay,
        allocator
    );
}

void asig_matrix_rec_destroy(asig_matrix_rec *self)
{
    if (!self)
    {
        return;
    }

    if (self->triggers)
    {
        self->base.allocator.free(self->base.allocator.context, self->triggers);
    }

    if (self->scratch)
    {
        self->base.allocator.free(self->base.allocator.context, self->scratch);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_matrix_rec_process(asig_matrix_rec *self)
{
    size_t size = self->matrix->width * self->matrix->height;

    if (self->pointer > size)
    {
        self->pointer = size;
    }

    size_t remaining = size - self->pointer;
    int count = remaining >= (size_t)self->base.bufsize ? self->base.bufsize : (int)remaining;

    memset(self->triggers, 0, (size_t)self->base.bufsize * sizeof(*self->triggers));

    if (remaining < (size_t)self->base.bufsize && self->recording_active)
    {
        self->triggers[count > 0 ? count - 1 : 0] = 1;
        self->recording_active = 0;
    }

    asig_sample fade = self->fade_samples;
    if (fade > (asig_sample)size)
    {
        fade = (asig_sample)size;
    }

    size_t upper_bound = (size_t)((asig_sample)size - fade);
    int recorded = 0;

    for (int i = 0; i < count; i++)
    {
        if (self->delay_count < self->delay)
        {
            self->delay_count++;
        }
        else
        {
            asig_sample gain;
            if ((asig_sample)self->pointer < fade)
            {
                gain = (asig_sample)self->pointer / fade;
            }
            else if (self->pointer > upper_bound)
            {
                gain = (asig_sample)(size - self->pointer) / fade;
            }
            else
            {
                gain = 1;
            }

            self->scratch[recorded++] = self->input->data[i] * gain;
            self->pointer++;
        }
    }

    asig_matrix_record_chunk(self->matrix, self->scratch, recorded);
}

void asig_matrix_rec_reset(asig_matrix_rec *self)
{
    self->pointer = 0;
    self->delay_count = 0;
    self->recording_active = 1;
}

void asig_matrix_rec_play(asig_matrix_rec *self)
{
    asig_matrix_rec_reset(self);
    asig_object_play(&self->base);
}

asig_status asig_matrix_rec_set_matrix(asig_matrix_rec *self, asig_matrix *matrix)
{
    if (!self || !asig_matrix_is_valid(matrix))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->matrix = matrix;
    return ASIG_OK;
}

asig_status asig_matrix_rec_set_input(asig_matrix_rec *self, const asig_stream *source)
{
    if (!self || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = source;
    return ASIG_OK;
}
