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

#include "compress.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Preserve the original sample-precision transcendental operations. */
#ifdef ASIG_USE_DOUBLE
#define COMPRESS_EXP exp
#define COMPRESS_LOG10 log10
#define COMPRESS_POW pow
#else
#define COMPRESS_EXP expf
#define COMPRESS_LOG10 log10f
#define COMPRESS_POW powf
#endif // ASIG_USE_DOUBLE

static asig_sample compress_clip(asig_sample x)
{
    if (x < 1.0e-20)
    {
        return 1.0e-20;
    }
    else if (x > 1.0)
    {
        return 1.0;
    }
    else
    {
        return x;
    }
}

static void process_controls(
    asig_compress *self,
    asig_sample risetime,
    asig_sample falltime,
    asig_sample thresh,
    asig_sample ratio
)
{
    asig_sample samp, ampthresh, absin, indb, diff, outdb, outa;
    asig_sample kneethresh, kneescl, knee, kneeratio, inv_knee_range;
    int i;
    long ind;
    const asig_sample *in = self->input->data;

    if (risetime <= 0.0)
    {
        risetime = 0.001;
    }

    if (falltime <= 0.0)
    {
        falltime = 0.001;
    }

    ratio = 1.0 / ratio;
    risetime = COMPRESS_EXP(-1.0 / (self->base.sr * risetime));
    falltime = COMPRESS_EXP(-1.0 / (self->base.sr * falltime));
    knee = self->knee * 0.999 + 0.001; /* 0 = hard knee, 1 = soft knee */
    thresh += 3.0 * self->knee;

    if (thresh > 0.0)
    {
        thresh = 0.0;
    }

    ampthresh = COMPRESS_POW(10.0, thresh * 0.05); /* up to 3 dB above threshold */
    kneethresh = COMPRESS_POW(10.0, (thresh - (self->knee * 8.5 + 0.5)) * 0.05); /* up to 6 dB under threshold */
    inv_knee_range = 1.0 / (ampthresh - kneethresh);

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

        /* Compress signal */
        outa = 1.0;

        if (self->follow > ampthresh)   /* Above threshold */
        {
            indb = 20.0 * COMPRESS_LOG10(self->follow + 1.0e-20);
            diff = indb - thresh;
            outdb = diff - diff * ratio;
            outa = COMPRESS_POW(10.0, -outdb * 0.05);
        }
        else if (self->follow > kneethresh)   /* Under the knee */
        {
            kneescl = (self->follow - kneethresh) * inv_knee_range;
            kneeratio = (((knee + 1.0) * kneescl) / (knee + kneescl)) * (ratio - 1.0) + 1.0;
            indb = 20.0 * COMPRESS_LOG10(self->follow + 1.0e-20);
            diff = indb - thresh;
            outdb = diff - diff * kneeratio;
            outa = COMPRESS_POW(10.0, -outdb * 0.05);
        }

        if (self->output_amp == 0)
        {
            self->base.data[i] = samp * compress_clip(outa);
        }
        else
        {
            self->base.data[i] = compress_clip(outa);
        }
    }
}

static void process_mode_0(asig_compress *self)
{
    process_controls(self, self->risetime, self->falltime, self->thresh, self->ratio);
}

static void process_mode_1(asig_compress *self)
{
    process_controls(self, self->risetime_stream->data[0], self->falltime, self->thresh, self->ratio);
}

static void process_mode_2(asig_compress *self)
{
    process_controls(self, self->risetime, self->falltime_stream->data[0], self->thresh, self->ratio);
}

static void process_mode_3(asig_compress *self)
{
    process_controls(self, self->risetime_stream->data[0], self->falltime_stream->data[0], self->thresh, self->ratio);
}

static void process_mode_4(asig_compress *self)
{
    process_controls(self, self->risetime, self->falltime, self->thresh_stream->data[0], self->ratio);
}

static void process_mode_5(asig_compress *self)
{
    process_controls(self, self->risetime_stream->data[0], self->falltime, self->thresh_stream->data[0], self->ratio);
}

static void process_mode_6(asig_compress *self)
{
    process_controls(self, self->risetime, self->falltime_stream->data[0], self->thresh_stream->data[0], self->ratio);
}

static void process_mode_7(asig_compress *self)
{
    process_controls(
        self,
        self->risetime_stream->data[0],
        self->falltime_stream->data[0],
        self->thresh_stream->data[0],
        self->ratio
    );
}

static void process_mode_8(asig_compress *self)
{
    process_controls(self, self->risetime, self->falltime, self->thresh, self->ratio_stream->data[0]);
}

static void process_mode_9(asig_compress *self)
{
    process_controls(self, self->risetime_stream->data[0], self->falltime, self->thresh, self->ratio_stream->data[0]);
}

static void process_mode_10(asig_compress *self)
{
    process_controls(self, self->risetime, self->falltime_stream->data[0], self->thresh, self->ratio_stream->data[0]);
}

static void process_mode_11(asig_compress *self)
{
    process_controls(
        self,
        self->risetime_stream->data[0],
        self->falltime_stream->data[0],
        self->thresh,
        self->ratio_stream->data[0]
    );
}

static void process_mode_12(asig_compress *self)
{
    process_controls(self, self->risetime, self->falltime, self->thresh_stream->data[0], self->ratio_stream->data[0]);
}

static void process_mode_13(asig_compress *self)
{
    process_controls(
        self,
        self->risetime_stream->data[0],
        self->falltime,
        self->thresh_stream->data[0],
        self->ratio_stream->data[0]
    );
}

static void process_mode_14(asig_compress *self)
{
    process_controls(
        self,
        self->risetime,
        self->falltime_stream->data[0],
        self->thresh_stream->data[0],
        self->ratio_stream->data[0]
    );
}

static void process_mode_15(asig_compress *self)
{
    process_controls(
        self,
        self->risetime_stream->data[0],
        self->falltime_stream->data[0],
        self->thresh_stream->data[0],
        self->ratio_stream->data[0]
    );
}

static void select_kernel(asig_compress *self)
{
    /* Each bit selects the first sample of a control stream instead of a retained scalar. */
    static void (*const kernels[16])(asig_compress *) = {
        process_mode_0, process_mode_1, process_mode_2, process_mode_3,
        process_mode_4, process_mode_5, process_mode_6, process_mode_7,
        process_mode_8, process_mode_9, process_mode_10, process_mode_11,
        process_mode_12, process_mode_13, process_mode_14, process_mode_15
    };
    int mode = (self->risetime_stream != NULL) + 2 * (self->falltime_stream != NULL) +
        4 * (self->thresh_stream != NULL) + 8 * (self->ratio_stream != NULL);
    self->kernel = kernels[mode];
}

static void compress_callback(void *object)
{
    asig_compress_process(object);
}

asig_status asig_compress_init(
    asig_compress *self,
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
    double ring_size = 0.025 * sample_rate + 0.5;
    if (!asig_allocator_is_valid(&selected) || !asig_stream_is_valid(input, frames) ||
        !isfinite(ring_size) || ring_size < 1 || ring_size >= (double)LONG_MAX ||
        ring_size >= (double)(SIZE_MAX / sizeof(asig_sample)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, compress_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->lh_size = (long)ring_size;
    self->lh_buffer = selected.alloc(selected.context, ((size_t)self->lh_size + 1) * sizeof(asig_sample));
    if (!self->lh_buffer)
    {
        asig_compress_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->lh_buffer, 0, ((size_t)self->lh_size + 1) * sizeof(asig_sample));
    self->input = input;
    self->thresh = -20;
    self->ratio = 2;
    self->risetime = 0.01;
    self->falltime = 0.1;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_compress_init_from_server(
    asig_compress *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_compress_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_compress_process(asig_compress *self)
{
    self->kernel(self);
    self->base.postprocess(&self->base);
}

asig_status asig_compress_set_input(asig_compress *self, const asig_stream *input)
{
    if (!self || !asig_stream_is_valid(input, self->base.bufsize) || input->data == self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

void asig_compress_destroy(asig_compress *self)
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

asig_status asig_compress_set_risetime(asig_compress *self, double value)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->risetime = value;
    self->risetime_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_compress_set_risetime_stream(asig_compress *self, const asig_stream *source)
{
    if (!self || (source &&
        (!asig_stream_is_valid(source, self->base.bufsize) || source->data == self->base.data)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->risetime_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_compress_set_falltime(asig_compress *self, double value)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->falltime = value;
    self->falltime_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_compress_set_falltime_stream(asig_compress *self, const asig_stream *source)
{
    if (!self || (source &&
        (!asig_stream_is_valid(source, self->base.bufsize) || source->data == self->base.data)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->falltime_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_compress_set_thresh(asig_compress *self, double value)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->thresh = value;
    self->thresh_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_compress_set_thresh_stream(asig_compress *self, const asig_stream *source)
{
    if (!self || (source &&
        (!asig_stream_is_valid(source, self->base.bufsize) || source->data == self->base.data)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->thresh_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_compress_set_ratio(asig_compress *self, double value)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->ratio = value;
    self->ratio_stream = NULL;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_compress_set_ratio_stream(asig_compress *self, const asig_stream *source)
{
    if (!self || (source &&
        (!asig_stream_is_valid(source, self->base.bufsize) || source->data == self->base.data)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->ratio_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_compress_set_lookahead(asig_compress *self, double milliseconds)
{
    if (!self || !isfinite(milliseconds))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_sample narrowed = milliseconds;
    if (!isfinite(narrowed) || narrowed < 0 || narrowed > 25)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    double samples = narrowed * 0.001 * self->base.sr;
    if (!isfinite(samples) || samples < 0 || samples >= (double)LONG_MAX || samples >= (double)self->lh_size + 1)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->lh_delay = (long)samples;

    return ASIG_OK;
}

asig_status asig_compress_set_knee(asig_compress *self, double value)
{
    if (!self || !isfinite(value))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_sample narrowed = value;
    if (!isfinite(narrowed) || narrowed < 0 || narrowed > 1)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->knee = narrowed;

    return ASIG_OK;
}

asig_status asig_compress_set_output_amp(asig_compress *self, int value)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->output_amp = value;

    return ASIG_OK;
}
