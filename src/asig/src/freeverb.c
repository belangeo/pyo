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

#include "freeverb.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Build-selected square root preserves sample-precision mixing. */
#ifdef ASIG_USE_DOUBLE
#define FREEVERB_SQRT sqrt
#else
#define FREEVERB_SQRT sqrtf
#endif // ASIG_USE_DOUBLE

/* Reference sample rate in Hz for fixed delay tuning. */
#define DEFAULT_SAMPLE_RATE   44100.0

/* Eight parallel comb tuning delays in seconds. */
static const asig_sample comb_delays[ASIG_FREEVERB_COMBS] =
{
    1116.0 / DEFAULT_SAMPLE_RATE,
    1188.0 / DEFAULT_SAMPLE_RATE,
    1277.0 / DEFAULT_SAMPLE_RATE,
    1356.0 / DEFAULT_SAMPLE_RATE,
    1422.0 / DEFAULT_SAMPLE_RATE,
    1491.0 / DEFAULT_SAMPLE_RATE,
    1557.0 / DEFAULT_SAMPLE_RATE,
    1617.0 / DEFAULT_SAMPLE_RATE
};

/* Four serial allpass tuning delays in seconds. */
static const asig_sample allpass_delays[ASIG_FREEVERB_ALLPASSES] =
{
    556.0 / DEFAULT_SAMPLE_RATE,
    441.0 / DEFAULT_SAMPLE_RATE,
    341.0 / DEFAULT_SAMPLE_RATE,
    225.0 / DEFAULT_SAMPLE_RATE
};

/* Wet network output normalization. */
static const asig_sample fixed_gain   = 0.015;
/* Control-to-damping coefficient scale. */
static const asig_sample scale_damp   = 0.5;
/* Room control feedback scale. */
static const asig_sample scale_room   = 0.29;
/* Minimum comb feedback coefficient. */
static const asig_sample offset_room  = 0.7;
/* Fixed allpass feedback coefficient. */
static const asig_sample allpass_feedback = 0.5;

static asig_sample freeverb_clip(asig_sample x)
{
    if (x < 0)
    {
        return 0;
    }
    else if (x > 1)
    {
        return 1;
    }
    else
    {
        return x;
    }

}

static void freeverb_transform_iii(asig_freeverb *self)
{
    asig_sample x, feedback, damp, mix1, mix2;
    int i, j;

    const asig_sample *in = self->input->data;
    asig_sample siz = freeverb_clip(self->size);
    asig_sample dam = freeverb_clip(self->damp);
    asig_sample mix = freeverb_clip(self->mix);

    feedback = siz * scale_room + offset_room;
    damp = dam * scale_damp;

    mix1 = FREEVERB_SQRT(mix);
    mix2 = FREEVERB_SQRT(1.0 - mix);

    asig_sample *tmp = self->scratch;
    memset(tmp, 0, (size_t)self->base.bufsize * sizeof(*tmp));

    for (j = 0; j < self->base.bufsize; j++)
    {
        for (i = 0; i < ASIG_FREEVERB_COMBS; i++)
        {
            x = self->comb_buffer[i][self->comb_pos[i]];
            tmp[j] += x;
            self->comb_filter_state[i] = x + (self->comb_filter_state[i] - x) * damp;
            x = self->comb_filter_state[i] * feedback + in[j];
            self->comb_buffer[i][self->comb_pos[i]] = x;
            self->comb_pos[i]++;

            if (self->comb_pos[i] >= self->comb_samples[i])
            {
                self->comb_pos[i] = 0;
            }

        }
    }

    for (i = 0; i < ASIG_FREEVERB_ALLPASSES; i++)
    {
        for (j = 0; j < self->base.bufsize; j++)
        {
            x = self->allpass_buffer[i][self->allpass_pos[i]] - tmp[j];
            self->allpass_buffer[i][self->allpass_pos[i]] *= allpass_feedback;
            self->allpass_buffer[i][self->allpass_pos[i]] += tmp[j];
            self->allpass_pos[i]++;

            if (self->allpass_pos[i] >= self->allpass_samples[i])
            {
                self->allpass_pos[i] = 0;
            }

            tmp[j] = x;
        }
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = (tmp[i] * fixed_gain * mix1) + (in[i] * mix2);
    }
}

static void freeverb_transform_aii(asig_freeverb *self)
{
    asig_sample x, feedback, damp, mix1, mix2;
    int i, j;

    const asig_sample *in = self->input->data;
    const asig_sample *siz = self->size_stream->data;
    asig_sample dam = freeverb_clip(self->damp);
    asig_sample mix = freeverb_clip(self->mix);

    damp = dam * scale_damp;

    mix1 = FREEVERB_SQRT(mix);
    mix2 = FREEVERB_SQRT(1.0 - mix);

    asig_sample *tmp = self->scratch;
    memset(tmp, 0, (size_t)self->base.bufsize * sizeof(*tmp));

    for (j = 0; j < self->base.bufsize; j++)
    {
        feedback = freeverb_clip(siz[j]) * scale_room + offset_room;

        for (i = 0; i < ASIG_FREEVERB_COMBS; i++)
        {
            x = self->comb_buffer[i][self->comb_pos[i]];
            tmp[j] += x;
            self->comb_filter_state[i] = x + (self->comb_filter_state[i] - x) * damp;
            x = self->comb_filter_state[i] * feedback + in[j];
            self->comb_buffer[i][self->comb_pos[i]] = x;
            self->comb_pos[i]++;

            if (self->comb_pos[i] >= self->comb_samples[i])
            {
                self->comb_pos[i] = 0;
            }

        }
    }

    for (i = 0; i < ASIG_FREEVERB_ALLPASSES; i++)
    {
        for (j = 0; j < self->base.bufsize; j++)
        {
            x = self->allpass_buffer[i][self->allpass_pos[i]] - tmp[j];
            self->allpass_buffer[i][self->allpass_pos[i]] *= allpass_feedback;
            self->allpass_buffer[i][self->allpass_pos[i]] += tmp[j];
            self->allpass_pos[i]++;

            if (self->allpass_pos[i] >= self->allpass_samples[i])
            {
                self->allpass_pos[i] = 0;
            }

            tmp[j] = x;
        }
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = (tmp[i] * fixed_gain * mix1) + (in[i] * mix2);
    }
}

static void freeverb_transform_iai(asig_freeverb *self)
{
    asig_sample x, feedback, damp, mix1, mix2;
    int i, j;

    const asig_sample *in = self->input->data;
    asig_sample siz = freeverb_clip(self->size);
    const asig_sample *dam = self->damp_stream->data;
    asig_sample mix = freeverb_clip(self->mix);

    feedback = siz * scale_room + offset_room;

    mix1 = FREEVERB_SQRT(mix);
    mix2 = FREEVERB_SQRT(1.0 - mix);

    asig_sample *tmp = self->scratch;
    memset(tmp, 0, (size_t)self->base.bufsize * sizeof(*tmp));

    for (j = 0; j < self->base.bufsize; j++)
    {
        damp = freeverb_clip(dam[j]) * scale_damp;

        for (i = 0; i < ASIG_FREEVERB_COMBS; i++)
        {
            x = self->comb_buffer[i][self->comb_pos[i]];
            tmp[j] += x;
            self->comb_filter_state[i] = x + (self->comb_filter_state[i] - x) * damp;
            x = self->comb_filter_state[i] * feedback + in[j];
            self->comb_buffer[i][self->comb_pos[i]] = x;
            self->comb_pos[i]++;

            if (self->comb_pos[i] >= self->comb_samples[i])
            {
                self->comb_pos[i] = 0;
            }

        }
    }

    for (i = 0; i < ASIG_FREEVERB_ALLPASSES; i++)
    {
        for (j = 0; j < self->base.bufsize; j++)
        {
            x = self->allpass_buffer[i][self->allpass_pos[i]] - tmp[j];
            self->allpass_buffer[i][self->allpass_pos[i]] *= allpass_feedback;
            self->allpass_buffer[i][self->allpass_pos[i]] += tmp[j];
            self->allpass_pos[i]++;

            if (self->allpass_pos[i] >= self->allpass_samples[i])
            {
                self->allpass_pos[i] = 0;
            }

            tmp[j] = x;
        }
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = (tmp[i] * fixed_gain * mix1) + (in[i] * mix2);
    }
}

static void freeverb_transform_aai(asig_freeverb *self)
{
    asig_sample x, feedback, damp, mix1, mix2;
    int i, j;

    const asig_sample *in = self->input->data;
    const asig_sample *siz = self->size_stream->data;
    const asig_sample *dam = self->damp_stream->data;
    asig_sample mix = freeverb_clip(self->mix);

    mix1 = FREEVERB_SQRT(mix);
    mix2 = FREEVERB_SQRT(1.0 - mix);

    asig_sample *tmp = self->scratch;
    memset(tmp, 0, (size_t)self->base.bufsize * sizeof(*tmp));

    for (j = 0; j < self->base.bufsize; j++)
    {
        feedback = freeverb_clip(siz[j]) * scale_room + offset_room;
        damp = freeverb_clip(dam[j]) * scale_damp;

        for (i = 0; i < ASIG_FREEVERB_COMBS; i++)
        {
            x = self->comb_buffer[i][self->comb_pos[i]];
            tmp[j] += x;
            self->comb_filter_state[i] = x + (self->comb_filter_state[i] - x) * damp;
            x = self->comb_filter_state[i] * feedback + in[j];
            self->comb_buffer[i][self->comb_pos[i]] = x;
            self->comb_pos[i]++;

            if (self->comb_pos[i] >= self->comb_samples[i])
            {
                self->comb_pos[i] = 0;
            }

        }
    }

    for (i = 0; i < ASIG_FREEVERB_ALLPASSES; i++)
    {
        for (j = 0; j < self->base.bufsize; j++)
        {
            x = self->allpass_buffer[i][self->allpass_pos[i]] - tmp[j];
            self->allpass_buffer[i][self->allpass_pos[i]] *= allpass_feedback;
            self->allpass_buffer[i][self->allpass_pos[i]] += tmp[j];
            self->allpass_pos[i]++;

            if (self->allpass_pos[i] >= self->allpass_samples[i])
            {
                self->allpass_pos[i] = 0;
            }

            tmp[j] = x;
        }
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = (tmp[i] * fixed_gain * mix1) + (in[i] * mix2);
    }
}

static void freeverb_transform_iia(asig_freeverb *self)
{
    asig_sample x, feedback, damp, mix1, mix2, mixtmp;
    int i, j;

    const asig_sample *in = self->input->data;
    asig_sample siz = freeverb_clip(self->size);
    asig_sample dam = freeverb_clip(self->damp);
    const asig_sample *mix = self->mix_stream->data;

    feedback = siz * scale_room + offset_room;
    damp = dam * scale_damp;

    asig_sample *tmp = self->scratch;
    memset(tmp, 0, (size_t)self->base.bufsize * sizeof(*tmp));

    for (j = 0; j < self->base.bufsize; j++)
    {
        for (i = 0; i < ASIG_FREEVERB_COMBS; i++)
        {
            x = self->comb_buffer[i][self->comb_pos[i]];
            tmp[j] += x;
            self->comb_filter_state[i] = x + (self->comb_filter_state[i] - x) * damp;
            x = self->comb_filter_state[i] * feedback + in[j];
            self->comb_buffer[i][self->comb_pos[i]] = x;
            self->comb_pos[i]++;

            if (self->comb_pos[i] >= self->comb_samples[i])
            {
                self->comb_pos[i] = 0;
            }

        }
    }

    for (i = 0; i < ASIG_FREEVERB_ALLPASSES; i++)
    {
        for (j = 0; j < self->base.bufsize; j++)
        {
            x = self->allpass_buffer[i][self->allpass_pos[i]] - tmp[j];
            self->allpass_buffer[i][self->allpass_pos[i]] *= allpass_feedback;
            self->allpass_buffer[i][self->allpass_pos[i]] += tmp[j];
            self->allpass_pos[i]++;

            if (self->allpass_pos[i] >= self->allpass_samples[i])
            {
                self->allpass_pos[i] = 0;
            }

            tmp[j] = x;
        }
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        mixtmp = freeverb_clip(mix[i]);
        mix1 = FREEVERB_SQRT(mixtmp);
        mix2 = FREEVERB_SQRT(1.0 - mixtmp);
        self->base.data[i] = (tmp[i] * fixed_gain * mix1) + (in[i] * mix2);
    }
}

static void freeverb_transform_aia(asig_freeverb *self)
{
    asig_sample x, feedback, damp, mix1, mix2, mixtmp;
    int i, j;

    const asig_sample *in = self->input->data;
    const asig_sample *siz = self->size_stream->data;
    asig_sample dam = freeverb_clip(self->damp);
    const asig_sample *mix = self->mix_stream->data;

    damp = dam * scale_damp;

    asig_sample *tmp = self->scratch;
    memset(tmp, 0, (size_t)self->base.bufsize * sizeof(*tmp));

    for (j = 0; j < self->base.bufsize; j++)
    {
        feedback = freeverb_clip(siz[j]) * scale_room + offset_room;

        for (i = 0; i < ASIG_FREEVERB_COMBS; i++)
        {
            x = self->comb_buffer[i][self->comb_pos[i]];
            tmp[j] += x;
            self->comb_filter_state[i] = x + (self->comb_filter_state[i] - x) * damp;
            x = self->comb_filter_state[i] * feedback + in[j];
            self->comb_buffer[i][self->comb_pos[i]] = x;
            self->comb_pos[i]++;

            if (self->comb_pos[i] >= self->comb_samples[i])
            {
                self->comb_pos[i] = 0;
            }

        }
    }

    for (i = 0; i < ASIG_FREEVERB_ALLPASSES; i++)
    {
        for (j = 0; j < self->base.bufsize; j++)
        {
            x = self->allpass_buffer[i][self->allpass_pos[i]] - tmp[j];
            self->allpass_buffer[i][self->allpass_pos[i]] *= allpass_feedback;
            self->allpass_buffer[i][self->allpass_pos[i]] += tmp[j];
            self->allpass_pos[i]++;

            if (self->allpass_pos[i] >= self->allpass_samples[i])
            {
                self->allpass_pos[i] = 0;
            }

            tmp[j] = x;
        }
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        mixtmp = freeverb_clip(mix[i]);
        mix1 = FREEVERB_SQRT(mixtmp);
        mix2 = FREEVERB_SQRT(1.0 - mixtmp);
        self->base.data[i] = (tmp[i] * fixed_gain * mix1) + (in[i] * mix2);
    }
}

static void freeverb_transform_iaa(asig_freeverb *self)
{
    asig_sample x, feedback, damp, mix1, mix2, mixtmp;
    int i, j;

    const asig_sample *in = self->input->data;
    asig_sample siz = freeverb_clip(self->size);
    const asig_sample *dam = self->damp_stream->data;
    const asig_sample *mix = self->mix_stream->data;

    feedback = siz * scale_room + offset_room;

    asig_sample *tmp = self->scratch;
    memset(tmp, 0, (size_t)self->base.bufsize * sizeof(*tmp));

    for (j = 0; j < self->base.bufsize; j++)
    {
        damp = freeverb_clip(dam[j]) * scale_damp;

        for (i = 0; i < ASIG_FREEVERB_COMBS; i++)
        {
            x = self->comb_buffer[i][self->comb_pos[i]];
            tmp[j] += x;
            self->comb_filter_state[i] = x + (self->comb_filter_state[i] - x) * damp;
            x = self->comb_filter_state[i] * feedback + in[j];
            self->comb_buffer[i][self->comb_pos[i]] = x;
            self->comb_pos[i]++;

            if (self->comb_pos[i] >= self->comb_samples[i])
            {
                self->comb_pos[i] = 0;
            }

        }
    }

    for (i = 0; i < ASIG_FREEVERB_ALLPASSES; i++)
    {
        for (j = 0; j < self->base.bufsize; j++)
        {
            x = self->allpass_buffer[i][self->allpass_pos[i]] - tmp[j];
            self->allpass_buffer[i][self->allpass_pos[i]] *= allpass_feedback;
            self->allpass_buffer[i][self->allpass_pos[i]] += tmp[j];
            self->allpass_pos[i]++;

            if (self->allpass_pos[i] >= self->allpass_samples[i])
            {
                self->allpass_pos[i] = 0;
            }

            tmp[j] = x;
        }
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        mixtmp = freeverb_clip(mix[i]);
        mix1 = FREEVERB_SQRT(mixtmp);
        mix2 = FREEVERB_SQRT(1.0 - mixtmp);
        self->base.data[i] = (tmp[i] * fixed_gain * mix1) + (in[i] * mix2);
    }
}

static void freeverb_transform_aaa(asig_freeverb *self)
{
    asig_sample x, feedback, damp, mix1, mix2, mixtmp;
    int i, j;

    const asig_sample *in = self->input->data;
    const asig_sample *siz = self->size_stream->data;
    const asig_sample *dam = self->damp_stream->data;
    const asig_sample *mix = self->mix_stream->data;

    asig_sample *tmp = self->scratch;
    memset(tmp, 0, (size_t)self->base.bufsize * sizeof(*tmp));

    for (j = 0; j < self->base.bufsize; j++)
    {
        feedback = freeverb_clip(siz[j]) * scale_room + offset_room;
        damp = freeverb_clip(dam[j]) * scale_damp;

        for (i = 0; i < ASIG_FREEVERB_COMBS; i++)
        {
            x = self->comb_buffer[i][self->comb_pos[i]];
            tmp[j] += x;
            self->comb_filter_state[i] = x + (self->comb_filter_state[i] - x) * damp;
            x = self->comb_filter_state[i] * feedback + in[j];
            self->comb_buffer[i][self->comb_pos[i]] = x;
            self->comb_pos[i]++;

            if (self->comb_pos[i] >= self->comb_samples[i])
            {
                self->comb_pos[i] = 0;
            }

        }
    }

    for (i = 0; i < ASIG_FREEVERB_ALLPASSES; i++)
    {
        for (j = 0; j < self->base.bufsize; j++)
        {
            x = self->allpass_buffer[i][self->allpass_pos[i]] - tmp[j];
            self->allpass_buffer[i][self->allpass_pos[i]] *= allpass_feedback;
            self->allpass_buffer[i][self->allpass_pos[i]] += tmp[j];
            self->allpass_pos[i]++;

            if (self->allpass_pos[i] >= self->allpass_samples[i])
            {
                self->allpass_pos[i] = 0;
            }

            tmp[j] = x;
        }
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        mixtmp = freeverb_clip(mix[i]);
        mix1 = FREEVERB_SQRT(mixtmp);
        mix2 = FREEVERB_SQRT(1.0 - mixtmp);
        self->base.data[i] = (tmp[i] * fixed_gain * mix1) + (in[i] * mix2);
    }
}

static void freeverb_select_mode(asig_freeverb *self)
{
    /* Binary source flags select the eight cached scalar/audio kernels. */
    static void (*const kernels[8])(asig_freeverb *self) = {
        freeverb_transform_iii, freeverb_transform_aii, freeverb_transform_iai, freeverb_transform_aai,
        freeverb_transform_iia, freeverb_transform_aia, freeverb_transform_iaa, freeverb_transform_aaa
    };
    unsigned int mode = (self->size_stream != NULL) | ((self->damp_stream != NULL) << 1) |
        ((self->mix_stream != NULL) << 2);
    self->process = kernels[mode];
}

static void process_callback(void *object)
{
    asig_freeverb_process(object);
}

/* Preserve the sample-precision tuning constant and intermediate integer/sample conversions. */
static int freeverb_delay_samples(asig_sample delay, double sample_rate)
{
    double rounded = delay * sample_rate + 0.5;
    if (!isfinite(rounded) || rounded < 1 || rounded > INT_MAX - 1)
    {
        return 0;
    }

    asig_sample samples = (asig_sample)(int)rounded;
    if ((double)samples > INT_MAX - 1)
    {
        return 0;
    }

    return (int)samples;
}

asig_status asig_freeverb_init(
    asig_freeverb *self,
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
    if (!asig_allocator_is_valid(&selected) || !asig_sample_rate_is_valid(sample_rate) ||
        !asig_stream_is_valid(input, frames) || frames <= 0)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    size_t maximum = SIZE_MAX / sizeof(asig_sample);
    size_t count = (size_t)frames;
    if (count > maximum)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (int i = 0; i < ASIG_FREEVERB_COMBS; i++)
    {
        int length = freeverb_delay_samples(comb_delays[i], sample_rate);
        if (!length || (size_t)length + 1 > maximum - count)
        {
            return ASIG_INVALID_ARGUMENT;
        }

        self->comb_samples[i] = length;
        count += (size_t)length + 1;
    }

    for (int i = 0; i < ASIG_FREEVERB_ALLPASSES; i++)
    {
        int length = freeverb_delay_samples(allpass_delays[i], sample_rate);
        if (!length || (size_t)length + 1 > maximum - count)
        {
            return ASIG_INVALID_ARGUMENT;
        }

        self->allpass_samples[i] = length;
        count += (size_t)length + 1;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->storage = selected.alloc(selected.context, count * sizeof(asig_sample));
    if (!self->storage)
    {
        asig_freeverb_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    self->storage_samples = count;
    memset(self->storage, 0, count * sizeof(asig_sample));
    self->scratch = self->storage;
    asig_sample *next = self->storage + frames;
    for (int i = 0; i < ASIG_FREEVERB_COMBS; i++)
    {
        self->comb_buffer[i] = next;
        next += (size_t)self->comb_samples[i] + 1;
    }

    for (int i = 0; i < ASIG_FREEVERB_ALLPASSES; i++)
    {
        self->allpass_buffer[i] = next;
        next += (size_t)self->allpass_samples[i] + 1;
    }

    self->input = input;
    self->size = self->damp = self->mix = 0.5;
    freeverb_select_mode(self);

    return ASIG_OK;
}

asig_status asig_freeverb_init_from_server(
    asig_freeverb *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_freeverb_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

void asig_freeverb_destroy(asig_freeverb *self)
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

void asig_freeverb_process(asig_freeverb *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

void asig_freeverb_reset(asig_freeverb *self)
{
    if (!self || !self->storage)
    {
        return;
    }

    memset(self->storage, 0, self->storage_samples * sizeof(asig_sample));
    memset(self->comb_pos, 0, sizeof(self->comb_pos));
    memset(self->comb_filter_state, 0, sizeof(self->comb_filter_state));
    memset(self->allpass_pos, 0, sizeof(self->allpass_pos));
}

asig_status asig_freeverb_set_input(asig_freeverb *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_freeverb_set_size(asig_freeverb *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->size = value;
    self->size_stream = source;
    freeverb_select_mode(self);

    return ASIG_OK;
}

asig_status asig_freeverb_set_damp(asig_freeverb *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->damp = value;
    self->damp_stream = source;
    freeverb_select_mode(self);

    return ASIG_OK;
}

asig_status asig_freeverb_set_mix(asig_freeverb *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->mix = value;
    self->mix_stream = source;
    freeverb_select_mode(self);

    return ASIG_OK;
}
