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

#include "snap.h"
#include "utils_internal.h"

static asig_sample convert(asig_snap *self)
{
    int midival;
    asig_sample val;

    midival = utils_integer(self->value);

    if (self->scale == 1)
    {
        val = 8.1757989156437 * UTILS_POW(1.0594630943593, midival);
    }
    else if (self->scale == 2)
    {
        val = UTILS_POW(1.0594630943593, (double)midival - 60);
    }
    else
    {
        val = midival;
    }

    return val;
}

/* Render Snap using the selected numerical control mode. */
static void kernel_generate(asig_snap *self)
{
    int i, j, pos;
    asig_sample intmp, diff, difftmp;
    const asig_sample *in = self->input_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (!isfinite(in[i]) || (double)in[i] < INT_MIN || (double)in[i] >= INT_MAX)
        {
            self->base.data[i] = self->value;
            continue;
        }

        if (in[i] < (self->last_input - 0.001) || in[i] > (self->last_input + 0.001))
        {
            int oct = 0;
            self->last_input = intmp = in[i];

            if ((double)intmp / self->high_bound > 1024)
            {
                oct = (int)floor((double)intmp / self->high_bound);
                intmp = (asig_sample)fmod((double)intmp, self->high_bound);
            }

            while (intmp >= self->high_bound)
            {
                oct++;
                intmp -= self->high_bound;
            }

            diff = UTILS_FABS(self->choice[0] - intmp);
            pos = 0;

            for (j = 1; j < self->choice_count; j++)
            {
                difftmp = UTILS_FABS(self->choice[j] - intmp);

                if (difftmp < diff)
                {
                    diff = difftmp;
                    pos = j;
                }
            }

            self->value = self->choice[pos] + ((int64_t)self->high_bound * oct);
            self->value = convert(self);
        }

        self->base.data[i] = self->value;
    }
}

/* Cache dispatch after a control or connection changes. */
static void select_process(asig_snap *self)
{
    self->process = kernel_generate;
}

/* Native scheduler owner; no Python state enters the numerical object. */
static void process_callback(void *object)
{
    asig_snap_process(object);
}

asig_status asig_snap_init(asig_snap *self, double sample_rate, int frames, const asig_allocator *allocator)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->high_bound = 12;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_snap_init_from_server(asig_snap *self, const asig_server *server, const asig_allocator *allocator)
{
    return asig_snap_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_snap_process(asig_snap *self)
{
    if (!self->input_stream || !self->choice_count)
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
        return;
    }

    self->process(self);
    self->base.postprocess(&self->base);
}

void asig_snap_destroy(asig_snap *self)
{
    if (!self)
    {
        return;
    }

    if (self->choice)
    {
        self->base.allocator.free(self->base.allocator.context, self->choice);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_snap_set_input(asig_snap *self, double value, const asig_stream *source)
{
    (void)value;
    if (!self || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_snap_set_scale(asig_snap *self, int mode)
{
    if (!self || mode < 0 || mode > 2)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->scale = mode;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_snap_set_choice(asig_snap *self, const asig_sample *values, size_t count)
{
    if (!self || !values || !count || count > INT_MAX || count > SIZE_MAX / sizeof(*values))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (size_t i = 0; i < count; i++)
    {
        if (!isfinite(values[i]))
        {
            return ASIG_INVALID_ARGUMENT;
        }
    }

    double period = values[count - 1] < 12 ? 12 : (floor((double)values[count - 1] / 12) + 1) * 12;
    if (!isfinite(period) || period > INT_MAX)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_sample *copy = self->base.allocator.alloc(self->base.allocator.context, count * sizeof(*copy));
    if (!copy)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memcpy(copy, values, count * sizeof(*copy));
    self->base.allocator.free(self->base.allocator.context, self->choice);
    self->choice = copy;
    self->choice_count = (int)count;
    self->high_bound = (int)period;

    return ASIG_OK;
}
