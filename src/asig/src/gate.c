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

#include "gate.h"

#include <limits.h>
#include <math.h>
#include <string.h>

#ifdef ASIG_USE_DOUBLE
/* Preserve the selected precision for envelope exponentials. */
#define GATE_EXP exp
/* Preserve the selected precision for threshold conversion. */
#define GATE_POW pow
#else
/* Preserve the selected precision for envelope exponentials. */
#define GATE_EXP expf
/* Preserve the selected precision for threshold conversion. */
#define GATE_POW powf
#endif // ASIG_USE_DOUBLE

/* Sample-precision fallback time used outside the all-audio control mode. */
static const asig_sample GATE_MIN_RAMP_TIME = 0.0001;

static void asig_gate_filters_iii(asig_gate *self)
{
    asig_sample samp, absin, thresh, ampthresh, risetime, falltime;
    int i, ind;

    const asig_sample *in = self->input->data;

    thresh = self->thresh;
    risetime = self->risetime;

    if (risetime <= 0.0)
    {
        risetime = GATE_MIN_RAMP_TIME;
    }


    falltime = self->falltime;

    if (falltime <= 0.0)
    {
        falltime = GATE_MIN_RAMP_TIME;
    }


    if (risetime != self->last_risetime)
    {
        self->rise_factor = GATE_EXP(-1.0 / (self->base.sr * risetime));
        self->last_risetime = risetime;
    }

    if (falltime != self->last_falltime)
    {
        self->fall_factor = GATE_EXP(-1.0 / (self->base.sr * falltime));
        self->last_falltime = falltime;
    }

    ampthresh = GATE_POW(10.0, thresh * 0.05);

    for (i = 0; i < self->base.bufsize; i++)
    {
        /* Follower */
        absin = in[i] * in[i];
        self->lpfollow = absin + self->lpfactor * (self->lpfollow - absin);

        /* asig_gate slope */
        if (self->lpfollow >= ampthresh)
        {
            self->gate = 1.0 + self->rise_factor * (self->gate - 1.0);
        }
        else
        {
            self->gate = self->fall_factor * self->gate;
        }


        /* Look ahead */
        ind = self->lh_in_count - self->lh_delay;

        if (ind < 0)
        {
            ind += self->lh_size;
        }


        samp = self->lh_buffer[ind];

        self->lh_buffer[self->lh_in_count] = in[i];
        self->lh_in_count++;

        if (self->lh_in_count >= self->lh_size)
        {
            self->lh_in_count = 0;
        }


        /* asig_gate the signal */
        if (self->output_amp == 0)
        {
            self->base.data[i] = samp * self->gate;
        }
        else
        {
            self->base.data[i] = self->gate;
        }
    }
}

static void asig_gate_filters_aii(asig_gate *self)
{
    asig_sample samp, absin, thresh, ampthresh, risetime, falltime;
    int i, ind;

    const asig_sample *in = self->input->data;
    const asig_sample *tr = self->thresh_stream->data;

    risetime = self->risetime;

    if (risetime <= 0.0)
    {
        risetime = GATE_MIN_RAMP_TIME;
    }


    falltime = self->falltime;

    if (falltime <= 0.0)
    {
        falltime = GATE_MIN_RAMP_TIME;
    }


    if (risetime != self->last_risetime)
    {
        self->rise_factor = GATE_EXP(-1.0 / (self->base.sr * risetime));
        self->last_risetime = risetime;
    }

    if (falltime != self->last_falltime)
    {
        self->fall_factor = GATE_EXP(-1.0 / (self->base.sr * falltime));
        self->last_falltime = falltime;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        thresh = tr[i];
        ampthresh = GATE_POW(10.0, thresh * 0.05);
        /* Follower */
        absin = in[i] * in[i];
        self->lpfollow = absin + self->lpfactor * (self->lpfollow - absin);

        /* asig_gate slope */
        if (self->lpfollow >= ampthresh)
        {
            self->gate = 1.0 + self->rise_factor * (self->gate - 1.0);
        }
        else
        {
            self->gate = self->fall_factor * self->gate;
        }


        /* Look ahead */
        ind = self->lh_in_count - self->lh_delay;

        if (ind < 0)
        {
            ind += self->lh_size;
        }


        samp = self->lh_buffer[ind];

        self->lh_buffer[self->lh_in_count] = in[i];
        self->lh_in_count++;

        if (self->lh_in_count >= self->lh_size)
        {
            self->lh_in_count = 0;
        }


        /* asig_gate the signal */
        if (self->output_amp == 0)
        {
            self->base.data[i] = samp * self->gate;
        }
        else
        {
            self->base.data[i] = self->gate;
        }
    }
}

static void asig_gate_filters_iai(asig_gate *self)
{
    asig_sample samp, absin, thresh, ampthresh, risetime, falltime;
    int i, ind;

    const asig_sample *in = self->input->data;

    thresh = self->thresh;
    const asig_sample *rise = self->risetime_stream->data;

    falltime = self->falltime;

    if (falltime <= 0.0)
    {
        falltime = GATE_MIN_RAMP_TIME;
    }


    if (falltime != self->last_falltime)
    {
        self->fall_factor = GATE_EXP(-1.0 / (self->base.sr * falltime));
        self->last_falltime = falltime;
    }

    ampthresh = GATE_POW(10.0, thresh * 0.05);

    for (i = 0; i < self->base.bufsize; i++)
    {
        risetime = rise[i];

        if (risetime <= 0.0)
        {
            risetime = GATE_MIN_RAMP_TIME;
        }


        if (risetime != self->last_risetime)
        {
            self->rise_factor = GATE_EXP(-1.0 / (self->base.sr * risetime));
            self->last_risetime = risetime;
        }

        /* Follower */
        absin = in[i] * in[i];
        self->lpfollow = absin + self->lpfactor * (self->lpfollow - absin);

        /* asig_gate slope */
        if (self->lpfollow >= ampthresh)
        {
            self->gate = 1.0 + self->rise_factor * (self->gate - 1.0);
        }
        else
        {
            self->gate = self->fall_factor * self->gate;
        }


        /* Look ahead */
        ind = self->lh_in_count - self->lh_delay;

        if (ind < 0)
        {
            ind += self->lh_size;
        }


        samp = self->lh_buffer[ind];

        self->lh_buffer[self->lh_in_count] = in[i];
        self->lh_in_count++;

        if (self->lh_in_count >= self->lh_size)
        {
            self->lh_in_count = 0;
        }


        /* asig_gate the signal */
        if (self->output_amp == 0)
        {
            self->base.data[i] = samp * self->gate;
        }
        else
        {
            self->base.data[i] = self->gate;
        }
    }
}

static void asig_gate_filters_aai(asig_gate *self)
{
    asig_sample samp, absin, thresh, ampthresh, risetime, falltime;
    int i, ind;

    const asig_sample *in = self->input->data;

    const asig_sample *tr = self->thresh_stream->data;
    const asig_sample *rise = self->risetime_stream->data;

    falltime = self->falltime;

    if (falltime <= 0.0)
    {
        falltime = GATE_MIN_RAMP_TIME;
    }


    if (falltime != self->last_falltime)
    {
        self->fall_factor = GATE_EXP(-1.0 / (self->base.sr * falltime));
        self->last_falltime = falltime;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        thresh = tr[i];
        ampthresh = GATE_POW(10.0, thresh * 0.05);
        risetime = rise[i];

        if (risetime <= 0.0)
        {
            risetime = GATE_MIN_RAMP_TIME;
        }


        if (risetime != self->last_risetime)
        {
            self->rise_factor = GATE_EXP(-1.0 / (self->base.sr * risetime));
            self->last_risetime = risetime;
        }

        /* Follower */
        absin = in[i] * in[i];
        self->lpfollow = absin + self->lpfactor * (self->lpfollow - absin);

        /* asig_gate slope */
        if (self->lpfollow >= ampthresh)
        {
            self->gate = 1.0 + self->rise_factor * (self->gate - 1.0);
        }
        else
        {
            self->gate = self->fall_factor * self->gate;
        }


        /* Look ahead */
        ind = self->lh_in_count - self->lh_delay;

        if (ind < 0)
        {
            ind += self->lh_size;
        }


        samp = self->lh_buffer[ind];

        self->lh_buffer[self->lh_in_count] = in[i];
        self->lh_in_count++;

        if (self->lh_in_count >= self->lh_size)
        {
            self->lh_in_count = 0;
        }


        /* asig_gate the signal */
        if (self->output_amp == 0)
        {
            self->base.data[i] = samp * self->gate;
        }
        else
        {
            self->base.data[i] = self->gate;
        }
    }
}

static void asig_gate_filters_iia(asig_gate *self)
{
    asig_sample samp, absin, thresh, ampthresh, risetime, falltime;
    int i, ind;

    const asig_sample *in = self->input->data;

    thresh = self->thresh;
    risetime = self->risetime;

    if (risetime <= 0.0)
    {
        risetime = GATE_MIN_RAMP_TIME;
    }


    const asig_sample *fall = self->falltime_stream->data;

    if (risetime != self->last_risetime)
    {
        self->rise_factor = GATE_EXP(-1.0 / (self->base.sr * risetime));
        self->last_risetime = risetime;
    }

    ampthresh = GATE_POW(10.0, thresh * 0.05);

    for (i = 0; i < self->base.bufsize; i++)
    {
        falltime = fall[i];

        if (falltime <= 0.0)
        {
            falltime = GATE_MIN_RAMP_TIME;
        }


        if (falltime != self->last_falltime)
        {
            self->fall_factor = GATE_EXP(-1.0 / (self->base.sr * falltime));
            self->last_falltime = falltime;
        }

        /* Follower */
        absin = in[i] * in[i];
        self->lpfollow = absin + self->lpfactor * (self->lpfollow - absin);

        /* asig_gate slope */
        if (self->lpfollow >= ampthresh)
        {
            self->gate = 1.0 + self->rise_factor * (self->gate - 1.0);
        }
        else
        {
            self->gate = self->fall_factor * self->gate;
        }


        /* Look ahead */
        ind = self->lh_in_count - self->lh_delay;

        if (ind < 0)
        {
            ind += self->lh_size;
        }


        samp = self->lh_buffer[ind];

        self->lh_buffer[self->lh_in_count] = in[i];
        self->lh_in_count++;

        if (self->lh_in_count >= self->lh_size)
        {
            self->lh_in_count = 0;
        }


        /* asig_gate the signal */
        if (self->output_amp == 0)
        {
            self->base.data[i] = samp * self->gate;
        }
        else
        {
            self->base.data[i] = self->gate;
        }
    }
}

static void asig_gate_filters_aia(asig_gate *self)
{
    asig_sample samp, absin, thresh, ampthresh, risetime, falltime;
    int i, ind;

    const asig_sample *in = self->input->data;

    const asig_sample *tr = self->thresh_stream->data;
    risetime = self->risetime;

    if (risetime <= 0.0)
    {
        risetime = GATE_MIN_RAMP_TIME;
    }


    const asig_sample *fall = self->falltime_stream->data;

    if (risetime != self->last_risetime)
    {
        self->rise_factor = GATE_EXP(-1.0 / (self->base.sr * risetime));
        self->last_risetime = risetime;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        thresh = tr[i];
        ampthresh = GATE_POW(10.0, thresh * 0.05);
        falltime = fall[i];

        if (falltime <= 0.0)
        {
            falltime = GATE_MIN_RAMP_TIME;
        }


        if (falltime != self->last_falltime)
        {
            self->fall_factor = GATE_EXP(-1.0 / (self->base.sr * falltime));
            self->last_falltime = falltime;
        }

        /* Follower */
        absin = in[i] * in[i];
        self->lpfollow = absin + self->lpfactor * (self->lpfollow - absin);

        /* asig_gate slope */
        if (self->lpfollow >= ampthresh)
        {
            self->gate = 1.0 + self->rise_factor * (self->gate - 1.0);
        }
        else
        {
            self->gate = self->fall_factor * self->gate;
        }


        /* Look ahead */
        ind = self->lh_in_count - self->lh_delay;

        if (ind < 0)
        {
            ind += self->lh_size;
        }


        samp = self->lh_buffer[ind];

        self->lh_buffer[self->lh_in_count] = in[i];
        self->lh_in_count++;

        if (self->lh_in_count >= self->lh_size)
        {
            self->lh_in_count = 0;
        }


        /* asig_gate the signal */
        if (self->output_amp == 0)
        {
            self->base.data[i] = samp * self->gate;
        }
        else
        {
            self->base.data[i] = self->gate;
        }
    }
}

static void asig_gate_filters_iaa(asig_gate *self)
{
    asig_sample samp, absin, thresh, ampthresh, risetime, falltime;
    int i, ind;

    const asig_sample *in = self->input->data;

    thresh = self->thresh;
    const asig_sample *rise = self->risetime_stream->data;
    const asig_sample *fall = self->falltime_stream->data;

    ampthresh = GATE_POW(10.0, thresh * 0.05);

    for (i = 0; i < self->base.bufsize; i++)
    {
        risetime = rise[i];

        if (risetime <= 0.0)
        {
            risetime = GATE_MIN_RAMP_TIME;
        }


        if (risetime != self->last_risetime)
        {
            self->rise_factor = GATE_EXP(-1.0 / (self->base.sr * risetime));
            self->last_risetime = risetime;
        }

        falltime = fall[i];

        if (falltime <= 0.0)
        {
            falltime = GATE_MIN_RAMP_TIME;
        }


        if (falltime != self->last_falltime)
        {
            self->fall_factor = GATE_EXP(-1.0 / (self->base.sr * falltime));
            self->last_falltime = falltime;
        }

        /* Follower */
        absin = in[i] * in[i];
        self->lpfollow = absin + self->lpfactor * (self->lpfollow - absin);

        /* asig_gate slope */
        if (self->lpfollow >= ampthresh)
        {
            self->gate = 1.0 + self->rise_factor * (self->gate - 1.0);
        }
        else
        {
            self->gate = self->fall_factor * self->gate;
        }


        /* Look ahead */
        ind = self->lh_in_count - self->lh_delay;

        if (ind < 0)
        {
            ind += self->lh_size;
        }


        samp = self->lh_buffer[ind];

        self->lh_buffer[self->lh_in_count] = in[i];
        self->lh_in_count++;

        if (self->lh_in_count >= self->lh_size)
        {
            self->lh_in_count = 0;
        }


        /* asig_gate the signal */
        if (self->output_amp == 0)
        {
            self->base.data[i] = samp * self->gate;
        }
        else
        {
            self->base.data[i] = self->gate;
        }
    }
}

static void asig_gate_filters_aaa(asig_gate *self)
{
    asig_sample samp, absin, thresh, ampthresh, risetime, falltime;
    int i, ind;

    const asig_sample *in = self->input->data;

    const asig_sample *tr = self->thresh_stream->data;
    const asig_sample *rise = self->risetime_stream->data;
    const asig_sample *fall = self->falltime_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        thresh = tr[i];
        ampthresh = GATE_POW(10.0, thresh * 0.05);
        risetime = rise[i];

        if (risetime <= 0.0)
        {
            risetime = 0.001;
        }


        if (risetime != self->last_risetime)
        {
            self->rise_factor = GATE_EXP(-1.0 / (self->base.sr * risetime));
            self->last_risetime = risetime;
        }

        falltime = fall[i];

        if (falltime <= 0.0)
        {
            falltime = 0.001;
        }


        if (falltime != self->last_falltime)
        {
            self->fall_factor = GATE_EXP(-1.0 / (self->base.sr * falltime));
            self->last_falltime = falltime;
        }

        /* Follower */
        absin = in[i] * in[i];
        self->lpfollow = absin + self->lpfactor * (self->lpfollow - absin);

        /* asig_gate slope */
        if (self->lpfollow >= ampthresh)
        {
            self->gate = 1.0 + self->rise_factor * (self->gate - 1.0);
        }
        else
        {
            self->gate = self->fall_factor * self->gate;
        }


        /* Look ahead */
        ind = self->lh_in_count - self->lh_delay;

        if (ind < 0)
        {
            ind += self->lh_size;
        }


        samp = self->lh_buffer[ind];

        self->lh_buffer[self->lh_in_count] = in[i];
        self->lh_in_count++;

        if (self->lh_in_count >= self->lh_size)
        {
            self->lh_in_count = 0;
        }


        /* asig_gate the signal */
        if (self->output_amp == 0)
        {
            self->base.data[i] = samp * self->gate;
        }
        else
        {
            self->base.data[i] = self->gate;
        }
    }
}

static void select_kernel(asig_gate *self)
{
    /* Bit order follows threshold, opening time and closing time respectively. */
    static void (*const kernels[8])(asig_gate *) = {
        asig_gate_filters_iii,
        asig_gate_filters_aii,
        asig_gate_filters_iai,
        asig_gate_filters_aai,
        asig_gate_filters_iia,
        asig_gate_filters_aia,
        asig_gate_filters_iaa,
        asig_gate_filters_aaa
    };
    int mode = (self->thresh_stream != NULL) + 2 * (self->risetime_stream != NULL) +
        4 * (self->falltime_stream != NULL);
    self->kernel = kernels[mode];
}

static void process_callback(void *object)
{
    asig_gate_process(object);
}

asig_status asig_gate_init(
    asig_gate *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    double ring_length = 0.025 * sample_rate + 0.5;
    if (!asig_allocator_is_valid(&selected) || !asig_sample_rate_is_valid(sample_rate) ||
        !asig_stream_is_valid(input, frames) || !isfinite(ring_length) || ring_length < 1 ||
        ring_length >= (double)INT_MAX + 1 ||
        ring_length >= (double)(SIZE_MAX / sizeof(asig_sample)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->lh_size = (long)ring_length;
    self->lh_buffer = selected.alloc(selected.context, ((size_t)self->lh_size + 1) * sizeof(*self->lh_buffer));
    if (!self->lh_buffer)
    {
        asig_gate_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->lh_buffer, 0, ((size_t)self->lh_size + 1) * sizeof(*self->lh_buffer));
    self->input = input;
    self->thresh = -70;
    self->risetime = 0.01;
    self->falltime = 0.05;
    self->last_risetime = -1;
    self->last_falltime = -1;
    self->rise_factor = self->fall_factor = 0.99;
    self->lpfactor = GATE_EXP(-1.0 / (self->base.sr / 20.0));
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_gate_init_from_server(
    asig_gate *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_gate_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_gate_destroy(asig_gate *self)
{
    if (!self)
    {
        return;
    }

    asig_allocator allocator = self->base.allocator;
    asig_object_destroy(&self->base);
    if (self->lh_buffer)
    {
        allocator.free(allocator.context, self->lh_buffer);
    }

    memset(self, 0, sizeof(*self));
}

asig_status asig_gate_set_input(asig_gate *self, const asig_stream *input)
{
    if (!self || !self->lh_buffer || !asig_stream_is_valid(input, self->base.bufsize) ||
        input->data == self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_gate_set_thresh(asig_gate *self, double value)
{
    if (!self || !self->lh_buffer)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->thresh = value;
    self->thresh_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_gate_set_thresh_stream(asig_gate *self, const asig_stream *source)
{
    if (!self || !self->lh_buffer || (source &&
        (!asig_stream_is_valid(source, self->base.bufsize) || source->data == self->base.data)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->thresh_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_gate_set_risetime(asig_gate *self, double value)
{
    if (!self || !self->lh_buffer)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->risetime = value;
    self->risetime_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_gate_set_risetime_stream(asig_gate *self, const asig_stream *source)
{
    if (!self || !self->lh_buffer || (source &&
        (!asig_stream_is_valid(source, self->base.bufsize) || source->data == self->base.data)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->risetime_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_gate_set_falltime(asig_gate *self, double value)
{
    if (!self || !self->lh_buffer)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->falltime = value;
    self->falltime_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_gate_set_falltime_stream(asig_gate *self, const asig_stream *source)
{
    if (!self || !self->lh_buffer || (source &&
        (!asig_stream_is_valid(source, self->base.bufsize) || source->data == self->base.data)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->falltime_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_gate_set_lookahead(asig_gate *self, double milliseconds)
{
    if (!self || !self->lh_buffer || !isfinite(milliseconds))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_sample narrowed = milliseconds;
    if (!isfinite(narrowed) || narrowed < 0 || narrowed > 25)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    double delay = narrowed * 0.001 * self->base.sr;
    if (!isfinite(delay) || delay < 0 || delay >= (double)INT_MAX + 1 ||
        delay >= (double)self->lh_size + 1)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->lh_delay = (long)delay;
    self->lookahead = milliseconds;

    return ASIG_OK;
}

asig_status asig_gate_set_output_amp(asig_gate *self, int value)
{
    if (!self || !self->lh_buffer)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->output_amp = value;

    return ASIG_OK;
}

void asig_gate_process(asig_gate *self)
{
    self->kernel(self);
    self->base.postprocess(&self->base);
}
