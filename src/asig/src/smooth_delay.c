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

#include "smooth_delay.h"

#include <limits.h>
#include <math.h>
#include <string.h>

static void asig_smooth_delay_process_ii(asig_smooth_delay *self)
{
    asig_sample val, xind, frac, sum;
    int i;
    long ind, xsamps = 0;

    const asig_sample *in = self->input->data;
    asig_sample del = self->delay;
    asig_sample feed = self->feedback;

    if (del < self->one_over_sr)
    {
        del = self->one_over_sr;
    }
    else if (del > self->max_delay)
    {
        del = self->max_delay;
    }

    if (feed < 0)
    {
        feed = 0.0;
    }
    else if (feed > 1)
    {
        feed = 1.0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (self->timer == 0)
        {
            self->current = (self->current + 1) % 2;
            self->sampdel = (long)(del * self->base.sr + 0.5);
            xsamps = (long)(self->crossfade * self->base.sr + 0.5);

            if (xsamps > self->sampdel)
            {
                xsamps = self->sampdel;
            }

            if (xsamps <= 0)
            {
                xsamps = 1;
            }

            if (self->current == 0)
            {
                self->sampdel1 = del * self->base.sr;
                self->inc1 = 1.0 / xsamps;
                self->inc2 = -self->inc1;
            }
            else
            {
                self->sampdel2 = del * self->base.sr;
                self->inc2 = 1.0 / xsamps;
                self->inc1 = -self->inc2;
            }
        }

        xind = self->in_count - self->sampdel1;

        while (xind < 0)
        {
            xind += self->size;
        }


        if (xind == self->size)
        {
            xind = 0;
        }


        ind = (long)xind;
        frac = xind - ind;
        val = self->buffer[ind] + (self->buffer[ind + 1] - self->buffer[ind]) * frac;
        sum = val * self->amp1;
        self->amp1 += self->inc1;

        if (self->amp1 < 0)
        {
            self->amp1 = 0.0;
        }
        else if (self->amp1 > 1)
        {
            self->amp1 = 1.0;
        }

        xind = self->in_count - self->sampdel2;

        while (xind < 0)
        {
            xind += self->size;
        }


        if (xind == self->size)
        {
            xind = 0;
        }


        ind = (long)xind;
        frac = xind - ind;
        val = self->buffer[ind] + (self->buffer[ind + 1] - self->buffer[ind]) * frac;
        sum += val * self->amp2;
        self->amp2 += self->inc2;

        if (self->amp2 < 0)
        {
            self->amp2 = 0.0;
        }
        else if (self->amp2 > 1)
        {
            self->amp2 = 1.0;
        }

        self->base.data[i] = sum;

        self->buffer[self->in_count] = in[i] + (sum * feed);

        if (self->in_count == 0)
        {
            self->buffer[self->size] = self->buffer[0];
        }


        self->in_count++;

        if (self->in_count >= self->size)
        {
            self->in_count = 0;
        }


        self->timer++;

        if (self->timer == self->sampdel)
        {
            self->timer = 0;
        }
    }
}

static void asig_smooth_delay_process_ai(asig_smooth_delay *self)
{
    asig_sample val, xind, frac, sum, del;
    int i;
    long ind, xsamps = 0;

    const asig_sample *in = self->input->data;
    const asig_sample *dl = self->delay_stream->data;
    asig_sample feed = self->feedback;

    if (feed < 0)
    {
        feed = 0.0;
    }
    else if (feed > 1)
    {
        feed = 1.0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (self->timer == 0)
        {
            del = dl[i];
            if (isnan(del))
            {
                del = self->one_over_sr;
            }


            if (del < self->one_over_sr)
            {
                del = self->one_over_sr;
            }
            else if (del > self->max_delay)
            {
                del = self->max_delay;
            }

            self->current = (self->current + 1) % 2;
            self->sampdel = (long)(del * self->base.sr + 0.5);
            xsamps = (long)(self->crossfade * self->base.sr + 0.5);

            if (xsamps > self->sampdel)
            {
                xsamps = self->sampdel;
            }

            if (xsamps <= 0)
            {
                xsamps = 1;
            }

            if (self->current == 0)
            {
                self->sampdel1 = del * self->base.sr;
                self->inc1 = 1.0 / xsamps;
                self->inc2 = -self->inc1;
            }
            else
            {
                self->sampdel2 = del * self->base.sr;
                self->inc2 = 1.0 / xsamps;
                self->inc1 = -self->inc2;
            }
        }

        xind = self->in_count - self->sampdel1;

        while (xind < 0)
        {
            xind += self->size;
        }


        if (xind == self->size)
        {
            xind = 0;
        }


        ind = (long)xind;
        frac = xind - ind;
        val = self->buffer[ind] + (self->buffer[ind + 1] - self->buffer[ind]) * frac;
        sum = val * self->amp1;
        self->amp1 += self->inc1;

        if (self->amp1 < 0)
        {
            self->amp1 = 0.0;
        }
        else if (self->amp1 > 1)
        {
            self->amp1 = 1.0;
        }

        xind = self->in_count - self->sampdel2;

        while (xind < 0)
        {
            xind += self->size;
        }


        if (xind == self->size)
        {
            xind = 0;
        }


        ind = (long)xind;
        frac = xind - ind;
        val = self->buffer[ind] + (self->buffer[ind + 1] - self->buffer[ind]) * frac;
        sum += val * self->amp2;
        self->amp2 += self->inc2;

        if (self->amp2 < 0)
        {
            self->amp2 = 0.0;
        }
        else if (self->amp2 > 1)
        {
            self->amp2 = 1.0;
        }

        self->base.data[i] = sum;

        self->buffer[self->in_count] = in[i] + (sum * feed);

        if (self->in_count == 0)
        {
            self->buffer[self->size] = self->buffer[0];
        }


        self->in_count++;

        if (self->in_count >= self->size)
        {
            self->in_count = 0;
        }


        self->timer++;

        if (self->timer == self->sampdel)
        {
            self->timer = 0;
        }
    }
}

static void asig_smooth_delay_process_ia(asig_smooth_delay *self)
{
    asig_sample val, xind, frac, sum, feed;
    int i;
    long ind, xsamps = 0;

    const asig_sample *in = self->input->data;
    asig_sample del = self->delay;
    const asig_sample *fd = self->feedback_stream->data;

    if (del < self->one_over_sr)
    {
        del = self->one_over_sr;
    }
    else if (del > self->max_delay)
    {
        del = self->max_delay;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        feed = fd[i];

        if (feed < 0)
        {
            feed = 0.0;
        }
        else if (feed > 1)
        {
            feed = 1.0;
        }

        if (self->timer == 0)
        {
            self->current = (self->current + 1) % 2;
            self->sampdel = (long)(del * self->base.sr + 0.5);
            xsamps = (long)(self->crossfade * self->base.sr + 0.5);

            if (xsamps > self->sampdel)
            {
                xsamps = self->sampdel;
            }

            if (xsamps <= 0)
            {
                xsamps = 1;
            }

            if (self->current == 0)
            {
                self->sampdel1 = del * self->base.sr;
                self->inc1 = 1.0 / xsamps;
                self->inc2 = -self->inc1;
            }
            else
            {
                self->sampdel2 = del * self->base.sr;
                self->inc2 = 1.0 / xsamps;
                self->inc1 = -self->inc2;
            }
        }

        xind = self->in_count - self->sampdel1;

        while (xind < 0)
        {
            xind += self->size;
        }


        if (xind == self->size)
        {
            xind = 0;
        }


        ind = (long)xind;
        frac = xind - ind;
        val = self->buffer[ind] + (self->buffer[ind + 1] - self->buffer[ind]) * frac;
        sum = val * self->amp1;
        self->amp1 += self->inc1;

        if (self->amp1 < 0)
        {
            self->amp1 = 0.0;
        }
        else if (self->amp1 > 1)
        {
            self->amp1 = 1.0;
        }

        xind = self->in_count - self->sampdel2;

        while (xind < 0)
        {
            xind += self->size;
        }


        if (xind == self->size)
        {
            xind = 0;
        }


        ind = (long)xind;
        frac = xind - ind;
        val = self->buffer[ind] + (self->buffer[ind + 1] - self->buffer[ind]) * frac;
        sum += val * self->amp2;
        self->amp2 += self->inc2;

        if (self->amp2 < 0)
        {
            self->amp2 = 0.0;
        }
        else if (self->amp2 > 1)
        {
            self->amp2 = 1.0;
        }

        self->base.data[i] = sum;

        self->buffer[self->in_count] = in[i] + (sum * feed);

        if (self->in_count == 0)
        {
            self->buffer[self->size] = self->buffer[0];
        }


        self->in_count++;

        if (self->in_count >= self->size)
        {
            self->in_count = 0;
        }


        self->timer++;

        if (self->timer == self->sampdel)
        {
            self->timer = 0;
        }
    }
}

static void asig_smooth_delay_process_aa(asig_smooth_delay *self)
{
    asig_sample val, xind, frac, sum, del, feed;
    int i;
    long ind, xsamps = 0;

    const asig_sample *in = self->input->data;
    const asig_sample *dl = self->delay_stream->data;
    const asig_sample *fd = self->feedback_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        feed = fd[i];

        if (feed < 0)
        {
            feed = 0.0;
        }
        else if (feed > 1)
        {
            feed = 1.0;
        }

        if (self->timer == 0)
        {
            del = dl[i];
            if (isnan(del))
            {
                del = self->one_over_sr;
            }


            if (del < self->one_over_sr)
            {
                del = self->one_over_sr;
            }
            else if (del > self->max_delay)
            {
                del = self->max_delay;
            }

            self->current = (self->current + 1) % 2;
            self->sampdel = (long)(del * self->base.sr + 0.5);
            xsamps = (long)(self->crossfade * self->base.sr + 0.5);

            if (xsamps > self->sampdel)
            {
                xsamps = self->sampdel;
            }

            if (xsamps <= 0)
            {
                xsamps = 1;
            }

            if (self->current == 0)
            {
                self->sampdel1 = del * self->base.sr;
                self->inc1 = 1.0 / xsamps;
                self->inc2 = -self->inc1;
            }
            else
            {
                self->sampdel2 = del * self->base.sr;
                self->inc2 = 1.0 / xsamps;
                self->inc1 = -self->inc2;
            }
        }

        xind = self->in_count - self->sampdel1;

        while (xind < 0)
        {
            xind += self->size;
        }


        if (xind == self->size)
        {
            xind = 0;
        }


        ind = (long)xind;
        frac = xind - ind;
        val = self->buffer[ind] + (self->buffer[ind + 1] - self->buffer[ind]) * frac;
        sum = val * self->amp1;
        self->amp1 += self->inc1;

        if (self->amp1 < 0)
        {
            self->amp1 = 0.0;
        }
        else if (self->amp1 > 1)
        {
            self->amp1 = 1.0;
        }

        xind = self->in_count - self->sampdel2;

        while (xind < 0)
        {
            xind += self->size;
        }


        if (xind == self->size)
        {
            xind = 0;
        }


        ind = (long)xind;
        frac = xind - ind;
        val = self->buffer[ind] + (self->buffer[ind + 1] - self->buffer[ind]) * frac;
        sum += val * self->amp2;
        self->amp2 += self->inc2;

        if (self->amp2 < 0)
        {
            self->amp2 = 0.0;
        }
        else if (self->amp2 > 1)
        {
            self->amp2 = 1.0;
        }

        self->base.data[i] = sum;

        self->buffer[self->in_count] = in[i] + (sum * feed);

        if (self->in_count == 0)
        {
            self->buffer[self->size] = self->buffer[0];
        }


        self->in_count++;

        if (self->in_count >= self->size)
        {
            self->in_count = 0;
        }


        self->timer++;

        if (self->timer == self->sampdel)
        {
            self->timer = 0;
        }
    }
}

static void select_kernel(asig_smooth_delay *self)
{
    /* First dimension selects audio delay; second dimension selects audio feedback. */
    static void (*const kernels[2][2])(asig_smooth_delay *) = {
        {asig_smooth_delay_process_ii, asig_smooth_delay_process_ia},
        {asig_smooth_delay_process_ai, asig_smooth_delay_process_aa}
    };
    self->kernel = kernels[self->delay_stream != NULL][self->feedback_stream != NULL];
}

static void process_callback(void *object)
{
    asig_smooth_delay_process(object);
}

/* Check values before any crossfade-to-integer conversion. */
static int crossfade_is_valid(asig_sample crossfade, double sample_rate)
{
    double count = crossfade * sample_rate + 0.5;

    return isfinite(crossfade) && isfinite(count) && count >= (double)LONG_MIN && count < (double)LONG_MAX;
}

asig_status asig_smooth_delay_init(
    asig_smooth_delay *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    double crossfade,
    double max_delay,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    asig_sample maximum = max_delay;
    asig_sample fade = crossfade;
    asig_sample reciprocal = 1.0 / sample_rate;
    double count = maximum * sample_rate + 0.5;
    if (!asig_allocator_is_valid(&selected) || !asig_sample_rate_is_valid(sample_rate) ||
        !asig_stream_is_valid(input, frames) || !isfinite(max_delay) || !isfinite(maximum) || maximum <= 0 ||
        !isfinite(crossfade) || !crossfade_is_valid(fade, sample_rate) ||
        !isfinite(reciprocal) || reciprocal <= 0 || !isfinite(count) || count < 1 ||
        count >= (double)LONG_MAX || count >= (double)(SIZE_MAX / sizeof(asig_sample)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    long ring_size = (long)count;
    asig_sample initial_position = -reciprocal;
    if (initial_position + ring_size == initial_position)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->size = ring_size;
    self->buffer = selected.alloc(selected.context, ((size_t)self->size + 1) * sizeof(*self->buffer));
    if (!self->buffer)
    {
        asig_smooth_delay_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->buffer, 0, ((size_t)self->size + 1) * sizeof(*self->buffer));
    self->input = input;
    self->delay = 0.25;
    self->feedback = 0;
    self->crossfade = fade;
    self->max_delay = maximum;
    self->one_over_sr = self->sampdel1 = self->sampdel2 = reciprocal;
    self->current = 1;
    self->amp1 = 0;
    self->amp2 = 1;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_smooth_delay_init_from_server(
    asig_smooth_delay *self,
    const asig_server *server,
    const asig_stream *input,
    double crossfade,
    double max_delay,
    const asig_allocator *allocator
)
{
    return asig_smooth_delay_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        crossfade,
        max_delay,
        allocator
    );
}

void asig_smooth_delay_destroy(asig_smooth_delay *self)
{
    if (!self)
    {
        return;
    }

    asig_allocator allocator = self->base.allocator;
    asig_object_destroy(&self->base);
    if (self->buffer)
    {
        allocator.free(allocator.context, self->buffer);
    }

    memset(self, 0, sizeof(*self));
}

asig_status asig_smooth_delay_set_input(asig_smooth_delay *self, const asig_stream *input)
{
    if (!self || !self->buffer || !asig_stream_is_valid(input, self->base.bufsize) || input->data == self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_smooth_delay_set_delay(asig_smooth_delay *self, double value)
{
    if (!self || !self->buffer || isnan(value))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->delay = value;
    self->delay_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_smooth_delay_set_delay_stream(asig_smooth_delay *self, const asig_stream *source)
{
    if (!self || !self->buffer || (source &&
        (!asig_stream_is_valid(source, self->base.bufsize) || source->data == self->base.data)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->delay_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_smooth_delay_set_feedback(asig_smooth_delay *self, double value)
{
    if (!self || !self->buffer)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->feedback = value;
    self->feedback_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_smooth_delay_set_feedback_stream(asig_smooth_delay *self, const asig_stream *source)
{
    if (!self || !self->buffer || (source &&
        (!asig_stream_is_valid(source, self->base.bufsize) || source->data == self->base.data)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->feedback_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_smooth_delay_set_crossfade(asig_smooth_delay *self, double value)
{
    asig_sample crossfade = value;
    if (!self || !self->buffer || !isfinite(value) || !crossfade_is_valid(crossfade, self->base.sr))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->crossfade = crossfade;

    return ASIG_OK;
}

void asig_smooth_delay_reset(asig_smooth_delay *self)
{
    if (!self || !self->buffer)
    {
        return;
    }

    memset(self->buffer, 0, ((size_t)self->size + 1) * sizeof(*self->buffer));
}

void asig_smooth_delay_process(asig_smooth_delay *self)
{
    self->kernel(self);
    self->base.postprocess(&self->base);
}
