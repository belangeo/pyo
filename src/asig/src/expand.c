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

#include "expand.h"

#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#ifdef ASIG_USE_DOUBLE
/* Preserve the original sample-precision transcendental mappings. */
#define expand_exp exp
/* Sample-precision logarithm. */
#define expand_log10 log10
/* Sample-precision power. */
#define expand_pow pow
#else
/* Preserve argument narrowing before the original float math functions. */
#define expand_exp expf
/* Sample-precision logarithm. */
#define expand_log10 log10f
/* Sample-precision power. */
#define expand_pow powf
#endif // ASIG_USE_DOUBLE

static asig_sample expand_clip(asig_sample value)
{
    if (value < 1.0e-20)
    {
        return 1.0e-20;
    }
    else if (value > 1.0)
    {
        return 1.0;
    }

    return value;
}

static void expand_callback(void *object)
{
    asig_expand_process(object);
}

static int source_is_valid(const asig_expand *self, const asig_stream *source)
{
    if (!self || !self->base.data || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return 0;
    }

    uintptr_t address = (uintptr_t)source->data;
    uintptr_t output = (uintptr_t)self->base.data;
    uintptr_t ring = (uintptr_t)self->lh_buffer;
    if ((address >= output && address - output < (size_t)self->base.bufsize * sizeof(asig_sample)) ||
        (address >= ring && address - ring < ((size_t)self->lh_size + 1) * sizeof(asig_sample)))
    {
        return 0;
    }

    return 1;
}

asig_status asig_expand_init(
    asig_expand *self,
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
    double length = 0.025 * sample_rate + 0.5;
    if (!asig_sample_rate_is_valid(sample_rate) || !isfinite(length) || length < 1 ||
        length >= (double)LONG_MAX || length + 1 > (double)(SIZE_MAX / sizeof(asig_sample)) ||
        !asig_stream_is_valid(input, frames) || frames <= 0)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, expand_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->lh_size = (long)length;
    self->lh_buffer = selected.alloc(selected.context, ((size_t)self->lh_size + 1) * sizeof(asig_sample));
    if (!self->lh_buffer)
    {
        asig_expand_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->lh_buffer, 0, ((size_t)self->lh_size + 1) * sizeof(asig_sample));
    self->input = input;
    self->downthresh = -60;
    self->upthresh = -20;
    self->ratio = 2;
    self->risetime = 0.01;
    self->falltime = 0.1;

    return ASIG_OK;
}

asig_status asig_expand_init_from_server(
    asig_expand *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_expand_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_expand_destroy(asig_expand *self)
{
    if (!self)
    {
        return;
    }

    if (self->lh_buffer)
    {
        self->base.allocator.free(self->base.allocator.context, self->lh_buffer);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_expand_set_input(asig_expand *self, const asig_stream *input)
{
    if (!source_is_valid(self, input))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_expand_set_downthresh(asig_expand *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->downthresh = value;
    self->downthresh_stream = NULL;

    return ASIG_OK;
}

asig_status asig_expand_set_downthresh_stream(asig_expand *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !source_is_valid(self, source)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->downthresh_stream = source;

    return ASIG_OK;
}

asig_status asig_expand_set_upthresh(asig_expand *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->upthresh = value;
    self->upthresh_stream = NULL;

    return ASIG_OK;
}

asig_status asig_expand_set_upthresh_stream(asig_expand *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !source_is_valid(self, source)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->upthresh_stream = source;

    return ASIG_OK;
}

asig_status asig_expand_set_ratio(asig_expand *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->ratio = value;
    self->ratio_stream = NULL;

    return ASIG_OK;
}

asig_status asig_expand_set_ratio_stream(asig_expand *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !source_is_valid(self, source)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->ratio_stream = source;

    return ASIG_OK;
}

asig_status asig_expand_set_risetime(asig_expand *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->risetime = value;
    self->risetime_stream = NULL;

    return ASIG_OK;
}

asig_status asig_expand_set_risetime_stream(asig_expand *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !source_is_valid(self, source)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->risetime_stream = source;

    return ASIG_OK;
}

asig_status asig_expand_set_falltime(asig_expand *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->falltime = value;
    self->falltime_stream = NULL;

    return ASIG_OK;
}

asig_status asig_expand_set_falltime_stream(asig_expand *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !source_is_valid(self, source)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->falltime_stream = source;

    return ASIG_OK;
}

asig_status asig_expand_set_lookahead(asig_expand *self, double milliseconds)
{
    if (!self || !self->base.data || !isfinite(milliseconds))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_sample narrowed = (asig_sample)milliseconds;
    if (!isfinite(narrowed) || narrowed < 0 || narrowed > 25)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    double delay = narrowed * 0.001 * self->base.sr;
    if (!isfinite(delay) || delay < 0 || delay >= (double)LONG_MAX || delay >= (double)self->lh_size + 1)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->lookahead = narrowed;
    self->lh_delay = (long)delay;

    return ASIG_OK;
}

asig_status asig_expand_set_output_amp(asig_expand *self, int enabled)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->output_amp = enabled;

    return ASIG_OK;
}

void asig_expand_process(asig_expand *self)
{
    asig_sample samp, absin, indb, diff, outa;
    asig_sample risetime, falltime, upthresh, downthresh, ratio;
    int i;
    long ind;

    asig_sample *in = self->input->data;

    risetime = self->risetime_stream ? self->risetime_stream->data[0] : self->risetime;

    if (risetime <= 0.0)
    {
        risetime = 0.001;
    }

    falltime = self->falltime_stream ? self->falltime_stream->data[0] : self->falltime;

    if (falltime <= 0.0)
    {
        falltime = 0.001;
    }

    upthresh = self->upthresh_stream ? self->upthresh_stream->data[0] : self->upthresh;

    if (upthresh > 0.0)
    {
        upthresh = 0.0;
    }

    downthresh = self->downthresh_stream ? self->downthresh_stream->data[0] : self->downthresh;

    if (downthresh < -120.0)
    {
        downthresh = -120.0;
    }
    else if (downthresh > upthresh)
    {
        downthresh = upthresh;
    }

    ratio = self->ratio_stream ? self->ratio_stream->data[0] : self->ratio;

    ratio = 1.0 / ratio;
    risetime = expand_exp(-1.0 / (self->base.sr * risetime));
    falltime = expand_exp(-1.0 / (self->base.sr * falltime));

    for (i = 0; i < self->base.bufsize; i++)
    {
        /* Envelope follower */
        absin = in[i];

        if (absin < 0.0)
        {
            absin = -absin;
        }

        if (self->follow < absin)
        {
            self->follow = absin + risetime * (self->follow - absin);
        }
        else
        {
            self->follow = absin + falltime * (self->follow - absin);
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

        /* Expand signal */
        outa = 1.0;
        indb = 20.0 * expand_log10(expand_clip(self->follow));

        if (indb > upthresh)   /* Above upper threshold */
        {
            diff = indb - upthresh;
            outa = expand_pow(10.0, (diff * ratio - diff) * 0.05);
        }
        else if (indb < downthresh)     /* Below lower threshold */
        {
            diff = downthresh - indb;
            outa = expand_pow(10.0, (diff - diff * ratio) * 0.05);
        }

        outa = 1.0 / outa;

        if (self->output_amp == 0)
        {
            self->base.data[i] = samp * outa;
        }
        else
        {
            self->base.data[i] = outa;
        }

    }

    self->base.postprocess(&self->base);
}
