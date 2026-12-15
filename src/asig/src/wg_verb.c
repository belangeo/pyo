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

#include "wg_verb.h"
#include "wg_verb_internal.h"

/* Common random modulation depth multiplier. */
static const asig_sample random_scaling = 0.5;
/* Nominal delay, jitter depth, rate and opposite-bank delay tuning. */
static const asig_sample reverb_params[8][4] =
{
    { 2473.0, 0.0010, 3.100, 2503.0 },
    { 2767.0, 0.0011, 3.500, 2749.0 },
    { 3217.0, 0.0017, 1.110, 3187.0 },
    { 3557.0, 0.0006, 3.973, 3583.0 },
    { 3907.0, 0.0010, 2.341, 3929.0 },
    { 4127.0, 0.0011, 1.897, 4093.0 },
    { 2143.0, 0.0017, 0.891, 2131.0 },
    { 1933.0, 0.0006, 3.221, 1951.0 }
};

/* Render the selected process_ii control mode. */
static void kernel_process_ii(asig_wg_verb *self)
{
    asig_sample val, x, x1, xind, frac, junction, inval, filt;
    int i, j, ind;

    const asig_sample *in = self->input_stream->data;
    asig_sample feed = self->feedback;
    asig_sample freq = self->cutoff;

    if (feed < 0)
    {
        feed = 0;
    }
    else if (feed > 1)
    {
        feed = 1;
    }

    if (freq != self->last_freq)
    {
        self->last_freq = freq;
        self->damp = 2.0 - WG_COS(WG_TWOPI * freq / self->base.sr);
        self->damp = (self->damp - WG_SQRT(self->damp * self->damp - 1.0));
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        inval = in[i];
        junction = self->total_signal * .25;
        self->total_signal = 0.0;

        for (j = 0; j < 8; j++)
        {
            self->rnd_time[j] += self->rnd_time_inc[j];

            if (self->rnd_time[j] < 0.0)
            {
                self->rnd_time[j] += 1.0;
            }
            else if (self->rnd_time[j] >= 1.0)
            {
                self->rnd_time[j] -= 1.0;
                self->rnd_old_value[j] = self->rnd_value[j];
                self->rnd_value[j] = self->rnd_range[j] * asig_random_uniform(
                    self->random_state ? self->random_state : &self->seed
                ) - self->rnd_half_range[j];
                self->rnd_diff[j] = self->rnd_value[j] - self->rnd_old_value[j];
            }

            self->rnd[j] = self->rnd_old_value[j] + self->rnd_diff[j] * self->rnd_time[j];

            xind = self->in_count[j] - (self->delays[j] + self->rnd[j]);

            if (xind < 0)
            {
                xind += self->size[j];
            }

            /* Bound an interpolation index at unusually short delay lengths. */
            if (xind <= -1.0 || xind >= self->size[j])
            {
                xind = (asig_sample)fmod((double)xind, (double)self->size[j]);
                if (xind < 0)
                {
                    xind += self->size[j];
                }
            }

            ind = (int)xind;
            frac = xind - ind;
            x = self->buffer[j][ind];
            x1 = self->buffer[j][ind + 1];
            val = x + (x1 - x) * frac;
            val *= feed;
            filt = (self->last_samples[j] - val) * self->damp + val;
            self->total_signal += filt;

            self->buffer[j][self->in_count[j]] = inval + junction - self->last_samples[j];
            self->last_samples[j] = filt;

            if(self->in_count[j] == 0)
            {
                self->buffer[j][self->size[j]] = self->buffer[j][0];
            }

            self->in_count[j]++;

            if (self->in_count[j] >= self->size[j])
            {
                self->in_count[j] = 0;
            }
        }

        self->base.data[i] = self->total_signal * 0.25;
    }
}

/* Render the selected process_ai control mode. */
static void kernel_process_ai(asig_wg_verb *self)
{
    asig_sample val, x, x1, xind, frac, junction, inval, filt, feed;
    int i, j, ind;

    const asig_sample *in = self->input_stream->data;
    asig_sample *feedback = self->feedback_stream->data;
    asig_sample freq = self->cutoff;

    if (freq != self->last_freq)
    {
        self->last_freq = freq;
        self->damp = 2.0 - WG_COS(WG_TWOPI * freq / self->base.sr);
        self->damp = (self->damp - WG_SQRT(self->damp * self->damp - 1.0));
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        inval = in[i];
        feed = feedback[i];

        if (feed < 0)
        {
            feed = 0;
        }
        else if (feed > 1)
        {
            feed = 1;
        }

        junction = self->total_signal * .25;
        self->total_signal = 0.0;

        for (j = 0; j < 8; j++)
        {
            self->rnd_time[j] += self->rnd_time_inc[j];

            if (self->rnd_time[j] < 0.0)
            {
                self->rnd_time[j] += 1.0;
            }
            else if (self->rnd_time[j] >= 1.0)
            {
                self->rnd_time[j] -= 1.0;
                self->rnd_old_value[j] = self->rnd_value[j];
                self->rnd_value[j] = self->rnd_range[j] * asig_random_uniform(
                    self->random_state ? self->random_state : &self->seed
                ) - self->rnd_half_range[j];
                self->rnd_diff[j] = self->rnd_value[j] - self->rnd_old_value[j];
            }

            self->rnd[j] = self->rnd_old_value[j] + self->rnd_diff[j] * self->rnd_time[j];

            xind = self->in_count[j] - (self->delays[j] + self->rnd[j]);

            if (xind < 0)
            {
                xind += self->size[j];
            }

            /* Bound an interpolation index at unusually short delay lengths. */
            if (xind <= -1.0 || xind >= self->size[j])
            {
                xind = (asig_sample)fmod((double)xind, (double)self->size[j]);
                if (xind < 0)
                {
                    xind += self->size[j];
                }
            }

            ind = (int)xind;
            frac = xind - ind;
            x = self->buffer[j][ind];
            x1 = self->buffer[j][ind + 1];
            val = x + (x1 - x) * frac;
            val *= feed;
            filt = (self->last_samples[j] - val) * self->damp + val;
            self->total_signal += filt;

            self->buffer[j][self->in_count[j]] = inval + junction - self->last_samples[j];
            self->last_samples[j] = filt;

            if(self->in_count[j] == 0)
            {
                self->buffer[j][self->size[j]] = self->buffer[j][0];
            }

            self->in_count[j]++;

            if (self->in_count[j] >= self->size[j])
            {
                self->in_count[j] = 0;
            }
        }

        self->base.data[i] = self->total_signal * 0.25;
    }
}

/* Render the selected process_ia control mode. */
static void kernel_process_ia(asig_wg_verb *self)
{
    asig_sample val, x, x1, xind, frac, junction, inval, filt, freq;
    int i, j, ind;

    const asig_sample *in = self->input_stream->data;
    asig_sample feed = self->feedback;
    asig_sample *cutoff = self->cutoff_stream->data;

    if (feed < 0)
    {
        feed = 0;
    }
    else if (feed > 1)
    {
        feed = 1;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        inval = in[i];
        freq = cutoff[i];

        if (freq != self->last_freq)
        {
            self->last_freq = freq;
            self->damp = 2.0 - WG_COS(WG_TWOPI * freq / self->base.sr);
            self->damp = (self->damp - WG_SQRT(self->damp * self->damp - 1.0));
        }

        junction = self->total_signal * .25;
        self->total_signal = 0.0;

        for (j = 0; j < 8; j++)
        {
            self->rnd_time[j] += self->rnd_time_inc[j];

            if (self->rnd_time[j] < 0.0)
            {
                self->rnd_time[j] += 1.0;
            }
            else if (self->rnd_time[j] >= 1.0)
            {
                self->rnd_time[j] -= 1.0;
                self->rnd_old_value[j] = self->rnd_value[j];
                self->rnd_value[j] = self->rnd_range[j] * asig_random_uniform(
                    self->random_state ? self->random_state : &self->seed
                ) - self->rnd_half_range[j];
                self->rnd_diff[j] = self->rnd_value[j] - self->rnd_old_value[j];
            }

            self->rnd[j] = self->rnd_old_value[j] + self->rnd_diff[j] * self->rnd_time[j];

            xind = self->in_count[j] - (self->delays[j] + self->rnd[j]);

            if (xind < 0)
            {
                xind += self->size[j];
            }

            /* Bound an interpolation index at unusually short delay lengths. */
            if (xind <= -1.0 || xind >= self->size[j])
            {
                xind = (asig_sample)fmod((double)xind, (double)self->size[j]);
                if (xind < 0)
                {
                    xind += self->size[j];
                }
            }

            ind = (int)xind;
            frac = xind - ind;
            x = self->buffer[j][ind];
            x1 = self->buffer[j][ind + 1];
            val = x + (x1 - x) * frac;
            val *= feed;
            filt = (self->last_samples[j] - val) * self->damp + val;
            self->total_signal += filt;

            self->buffer[j][self->in_count[j]] = inval + junction - self->last_samples[j];
            self->last_samples[j] = filt;

            if(self->in_count[j] == 0)
            {
                self->buffer[j][self->size[j]] = self->buffer[j][0];
            }

            self->in_count[j]++;

            if (self->in_count[j] >= self->size[j])
            {
                self->in_count[j] = 0;
            }
        }

        self->base.data[i] = self->total_signal * 0.25;
    }
}

/* Render the selected process_aa control mode. */
static void kernel_process_aa(asig_wg_verb *self)
{
    asig_sample val, x, x1, xind, frac, junction, inval, filt, feed, freq;
    int i, j, ind;

    const asig_sample *in = self->input_stream->data;
    asig_sample *feedback = self->feedback_stream->data;
    asig_sample *cutoff = self->cutoff_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        inval = in[i];
        feed = feedback[i];
        freq = cutoff[i];

        if (feed < 0)
        {
            feed = 0;
        }
        else if (feed > 1)
        {
            feed = 1;
        }

        if (freq != self->last_freq)
        {
            self->last_freq = freq;
            self->damp = 2.0 - WG_COS(WG_TWOPI * freq / self->base.sr);
            self->damp = (self->damp - WG_SQRT(self->damp * self->damp - 1.0));
        }

        junction = self->total_signal * .25;
        self->total_signal = 0.0;

        for (j = 0; j < 8; j++)
        {
            self->rnd_time[j] += self->rnd_time_inc[j];

            if (self->rnd_time[j] < 0.0)
            {
                self->rnd_time[j] += 1.0;
            }
            else if (self->rnd_time[j] >= 1.0)
            {
                self->rnd_time[j] -= 1.0;
                self->rnd_old_value[j] = self->rnd_value[j];
                self->rnd_value[j] = self->rnd_range[j] * asig_random_uniform(
                    self->random_state ? self->random_state : &self->seed
                ) - self->rnd_half_range[j];
                self->rnd_diff[j] = self->rnd_value[j] - self->rnd_old_value[j];
            }

            self->rnd[j] = self->rnd_old_value[j] + self->rnd_diff[j] * self->rnd_time[j];

            xind = self->in_count[j] - (self->delays[j] + self->rnd[j]);

            if (xind < 0)
            {
                xind += self->size[j];
            }

            /* Bound an interpolation index at unusually short delay lengths. */
            if (xind <= -1.0 || xind >= self->size[j])
            {
                xind = (asig_sample)fmod((double)xind, (double)self->size[j]);
                if (xind < 0)
                {
                    xind += self->size[j];
                }
            }

            ind = (int)xind;
            frac = xind - ind;
            x = self->buffer[j][ind];
            x1 = self->buffer[j][ind + 1];
            val = x + (x1 - x) * frac;
            val *= feed;
            filt = (self->last_samples[j] - val) * self->damp + val;
            self->total_signal += filt;

            self->buffer[j][self->in_count[j]] = inval + junction - self->last_samples[j];
            self->last_samples[j] = filt;

            if(self->in_count[j] == 0)
            {
                self->buffer[j][self->size[j]] = self->buffer[j][0];
            }

            self->in_count[j]++;

            if (self->in_count[j] >= self->size[j])
            {
                self->in_count[j] = 0;
            }
        }

        self->base.data[i] = self->total_signal * 0.25;
    }
}

/* Render the selected mix_i control mode. */
static void kernel_mix_i(asig_wg_verb *self)
{
    int i;
    asig_sample val;

    asig_sample mix = self->mix;
    const asig_sample *in = self->input_stream->data;

    if (mix < 0.0)
    {
        mix = 0.0;
    }
    else if (mix > 1.0)
    {
        mix = 1.0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        val = in[i] * (1.0 - mix) + self->base.data[i] * mix;
        self->base.data[i] = val;
    }
}

/* Render the selected mix_a control mode. */
static void kernel_mix_a(asig_wg_verb *self)
{
    int i;
    asig_sample mix, val;

    const asig_sample *mi = self->mix_stream->data;
    const asig_sample *in = self->input_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        mix = mi[i];

        if (mix < 0.0)
        {
            mix = 0.0;
        }
        else if (mix > 1.0)
        {
            mix = 1.0;
        }

        val = in[i] * (1.0 - mix) + self->base.data[i] * mix;
        self->base.data[i] = val;
    }
}

/* Select numerical kernels once after a control connection changes. */
static void select_process(asig_wg_verb *self)
{
    if (self->feedback_stream)
    {
        self->process = self->cutoff_stream ? kernel_process_aa : kernel_process_ai;
    }
    else
    {
        self->process = self->cutoff_stream ? kernel_process_ia : kernel_process_ii;
    }

    self->mix_process = self->mix_stream ? kernel_mix_a : kernel_mix_i;
}

/* Native stream callback; owner contains no Python state. */
static void process_callback(void *object)
{
    asig_wg_verb_process(object);
}

asig_status asig_wg_verb_init(asig_wg_verb *self, double sample_rate, int frames, const asig_allocator *allocator)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_sample_rate_is_valid(sample_rate) || sample_rate > 100000000 || frames <= 0)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->seed = 1;
    self->feedback = 0.5;
    self->cutoff = 5000.0;
    self->mix = 0.5;
    for (int i = 0; i < 8; i++)
    {
        self->rnd_time[i] = 1.0;
        self->rnd_time_inc[i] = reverb_params[i][2] * random_scaling / sample_rate;
        self->rnd_range[i] = reverb_params[i][1] * random_scaling * sample_rate;
        self->rnd_half_range[i] = self->rnd_range[i] * .5;
        self->delays[i] = reverb_params[i][0] * (sample_rate / 44100.0);
        self->size[i] = reverb_params[i][0] * (sample_rate / 44100.0) + (int)(reverb_params[i][1] * sample_rate + .5);
        if (self->size[i] < 1 || self->size[i] >= INT_MAX)
        {
            goto invalid;
        }

        self->storage_samples += (size_t)self->size[i] + 1;
    }

    if (self->storage_samples > SIZE_MAX / sizeof(asig_sample))
    {
        goto invalid;
    }

    self->storage = self->base.allocator.alloc(
        self->base.allocator.context,
        self->storage_samples * sizeof(asig_sample)
    );
    if (!self->storage)
    {
        asig_wg_verb_destroy(self);
        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->storage, 0, self->storage_samples * sizeof(asig_sample));
    asig_sample *cursor = self->storage;
    for (int i = 0; i < 8; i++)
    {
        self->buffer[i] = cursor;
        cursor += self->size[i] + 1;
    }

    select_process(self);

    return ASIG_OK;

invalid:
    asig_wg_verb_destroy(self);

    return ASIG_INVALID_ARGUMENT;
}

asig_status asig_wg_verb_init_from_server(
    asig_wg_verb *self,
    const asig_server *server,
    const asig_allocator *allocator
)
{
    return asig_wg_verb_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size( server ) : 0,
        allocator
    );
}

void asig_wg_verb_destroy(asig_wg_verb *self)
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

void asig_wg_verb_process(asig_wg_verb *self)
{
    if (!self->input_stream)
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
        return;
    }

    self->process(self);
    self->mix_process(self);
    self->base.postprocess(&self->base);
}

void asig_wg_verb_reset(asig_wg_verb *self)
{
    int i, j;

    for (i = 0; i < 8; i++)
    {
        self->in_count[i] = 0;
        self->last_samples[i] = 0.0;

        for (j = 0; j < (self->size[i] + 1); j++)
        {
            self->buffer[i][j] = 0.;
        }
    }

    self->total_signal = 0.0;
}

asig_status asig_wg_verb_set_input(asig_wg_verb *self, double value, const asig_stream *source)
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

asig_status asig_wg_verb_set_feedback(asig_wg_verb *self, double value, const asig_stream *source)
{
    if (!self || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->feedback = value;
    self->feedback_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_wg_verb_set_cutoff(asig_wg_verb *self, double value, const asig_stream *source)
{
    if (!self || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->cutoff = value;
    self->cutoff_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_wg_verb_set_mix(asig_wg_verb *self, double value, const asig_stream *source)
{
    if (!self || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->mix = value;
    self->mix_stream = source;
    select_process(self);

    return ASIG_OK;
}

void asig_wg_verb_set_random_state(asig_wg_verb *self, uint32_t *state)
{
    self->random_state = state;
}
