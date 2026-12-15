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

#include "resample.h"
#include "utils_internal.h"

/* Prepare polyphase coefficients into candidate storage before committing it. */
static void create_impulse(asig_resample *self, asig_sample *impulse)
{
    int i, half;
    asig_sample val, scl, sum, invSum, env, w;

    half = self->size / 2;
    sum = 0.0;
    w = UTILS_TWOPI * 0.49 / self->factor;

    for (i = 0; i < half; i++)
    {
        env = 0.5 * (1.0 - UTILS_COS(UTILS_TWOPI * i / self->size));
        scl = i - half;
        val = (UTILS_SIN(w * scl) / scl) * env;
        sum += val;
        impulse[i] = val;
    }

    sum *= 2.0;
    sum += w;
    invSum = 1.0 / sum;
    impulse[half] = w * invSum;

    for (i = 0; i < half; i++)
    {
        impulse[i] *= invSum;
    }

    for (i = half + 1; i < self->size; i++)
    {
        impulse[i] = impulse[self->size - i];
    }

    /* Create sub-filters. */
    for (i = 0; i < self->size; i++)
    {
        self->pimpulse[i % self->factor][(int)(i / self->factor)] = impulse[i];
    }
}

/* Render Resample using the selected numerical control mode. */
static void kernel_downsample(asig_resample *self)
{
    int i, j, k, tmp_count, len;
    asig_sample filtout;
    const asig_sample *in = self->input_stream->data;

    len = self->size / self->factor;

    if (self->size <= self->factor)
    {
        for (i = 0; i < self->base.bufsize; i++)
        {
            self->base.data[i] = in[i * self->factor];
        }
    }
    else
    {
        for (i = 0; i < self->base.bufsize; i++)
        {
            self->base.data[i] = 0.0;

            for (j = 0; j < self->factor; j++) // for each polyphase sub-filter...
            {
                filtout = 0.0;
                tmp_count = self->count;

                for (k = 0; k < len; k++) // ... apply filter...
                {
                    if (tmp_count < 0)
                    {
                        tmp_count += len;
                    }

                    filtout += self->pinput[j][tmp_count--] * self->pimpulse[j][k];
                }

                self->base.data[i] += filtout; // ... and sum.
            }

            // Input decomposition (input delay line in reverse order).
            self->count++;

            if (self->count == len)
            {
                self->count = 0;
            }

            for (j = 0; j < self->factor; j++)
            {
                self->pinput[self->factor - 1 - j][self->count] = in[i * self->factor + j];
            }
        }
    }
}

/* Render Resample using the selected numerical control mode. */
static void kernel_upsample(asig_resample *self)
{
    int i, j, k, tmp_count, len;
    asig_sample filtout;
    const asig_sample *in = self->input_stream->data;

    len = self->size / self->factor;

    if (self->size == 0)
    {
        for (i = 0; i < (self->base.bufsize / self->factor); i++)
        {
            j = i * self->factor;
            self->base.data[j] = in[i];

            for (k = 1; k < self->factor; k++)
            {
                self->base.data[j + k] = 0.0;
            }
        }
    }
    else if (self->size == self->factor)
    {
        for (i = 0; i < (self->base.bufsize / self->factor); i++)
        {
            for (k = 0; k < self->factor; k++)
            {
                self->base.data[i * self->factor + k] = in[i];
            }
        }
    }
    else
    {
        for (i = 0; i < self->base.bufsize / self->factor; i++)
        {
            for (j = 0; j < self->factor; j++) // for each polyphase sub-filter...
            {
                filtout = 0.0;
                tmp_count = self->count;

                for (k = 0; k < len; k++) // ... apply filter...
                {
                    if (tmp_count < 0)
                    {
                        tmp_count += len;
                    }

                    filtout += self->pinput[j][tmp_count--] * self->pimpulse[j][k];
                }

                self->base.data[i * self->factor + j] = filtout;
            }

            self->count++;

            if (self->count == len)
            {
                self->count = 0;
            }

            for (j = 0; j < self->factor; j++)
            {
                self->pinput[self->factor - 1 - j][self->count] = in[i];
            }
        }
    }
}

/* Cache dispatch after a control or connection changes. */
static void select_process(asig_resample *self)
{
    self->process = self->dir == 0 ? kernel_downsample : kernel_upsample;
}

/* Native scheduler owner; no Python state enters the numerical object. */
static void process_callback(void *object)
{
    asig_resample_process(object);
}

asig_status asig_resample_init(
    asig_resample *self,
    double sample_rate,
    int frames,
    int factor,
    int direction,
    int mode,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (factor < 1 || (direction != 0 && direction != 1) || frames < 1 ||
        (direction == 1 && frames % factor) || (direction == 0 && frames > INT_MAX / factor))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->factor = factor;
    self->dir = direction;
    self->input_frames = direction ? frames / factor : frames * factor;
    select_process(self);
    status = asig_resample_set_mode(self, mode);
    if (status != ASIG_OK)
    {
        asig_resample_destroy(self);
    }

    return status;
}

asig_status asig_resample_init_from_server(
    asig_resample *self,
    const asig_server *server,
    int mode,
    const asig_allocator *allocator
)
{
    int factor = 1, direction = 0;
    int previous = server ? asig_server_get_last_resampling(server) : 1;
    int current = server ? asig_server_get_resampling(server) : 1;
    if (previous == 1)
    {
        direction = current < 0 ? 0 : 1;
        factor = current < 0 ? -current : current;
    }
    else if (current == 1)
    {
        direction = previous < 0 ? 1 : 0;
        factor = previous < 0 ? -previous : previous;
    }

    return asig_resample_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        factor,
        direction,
        mode,
        allocator
    );
}

void asig_resample_process(asig_resample *self)
{
    if (!self->input_stream)
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
        return;
    }

    self->process(self);
    self->base.postprocess(&self->base);
}

void asig_resample_destroy(asig_resample *self)
{
    if (!self)
    {
        return;
    }

    if (self->workspace)
    {
        self->base.allocator.free(self->base.allocator.context, self->workspace);
    }

    if (self->rows)
    {
        self->base.allocator.free(self->base.allocator.context, self->rows);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_resample_set_input(asig_resample *self, double value, const asig_stream *source)
{
    (void)value;
    if (!self || !asig_stream_is_valid(source, self->input_frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_resample_set_mode(asig_resample *self, int mode)
{
    if (!self || mode < 0 || self->factor < 1 || mode > INT_MAX / self->factor)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    int size = self->factor * mode;
    asig_sample **rows = NULL;
    asig_sample *workspace = NULL, *impulse = NULL;
    if (mode >= 2)
    {
        if ((size_t)size > SIZE_MAX / (2 * sizeof(asig_sample)) ||
            (size_t)self->factor > SIZE_MAX / (2 * sizeof(asig_sample *)))
        {
            return ASIG_INVALID_ARGUMENT;
        }

        rows = self->base.allocator.alloc(self->base.allocator.context, (size_t)self->factor * 2 * sizeof(*rows));
        workspace = self->base.allocator.alloc(self->base.allocator.context, (size_t)size * 2 * sizeof(*workspace));
        impulse = self->base.allocator.alloc(self->base.allocator.context, (size_t)size * sizeof(*impulse));
        if (!rows || !workspace || !impulse)
        {
            self->base.allocator.free(self->base.allocator.context, rows);
            self->base.allocator.free(self->base.allocator.context, workspace);
            self->base.allocator.free(self->base.allocator.context, impulse);

            return ASIG_OUT_OF_MEMORY;
        }

        memset(workspace + size, 0, (size_t)size * sizeof(*workspace));
        for (int i = 0; i < self->factor; i++)
        {
            rows[i] = workspace + i * mode;
            rows[self->factor + i] = workspace + size + i * mode;
        }

        asig_resample candidate = *self;
        candidate.size = size;
        candidate.pimpulse = rows;
        candidate.pinput = rows + self->factor;
        create_impulse(&candidate, impulse);
    }

    self->base.allocator.free(self->base.allocator.context, impulse);
    self->base.allocator.free(self->base.allocator.context, self->rows);
    self->base.allocator.free(self->base.allocator.context, self->workspace);
    self->rows = rows;
    self->workspace = workspace;
    self->pimpulse = rows;
    self->pinput = rows ? rows + self->factor : NULL;
    self->size = size;
    if (mode >= 2)
    {
        self->count %= mode;
    }

    return ASIG_OK;
}
