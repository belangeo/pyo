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

#include "st_reverb.h"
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

/* Prime-number early reflection delays at 44100 Hz. */
static const asig_sample first_ref_delays[NUM_REFS] = {283, 467, 587, 677, 757, 911, 1117, 1223, 1307, 1429, 1553, 1613, 1783};

/* Render the selected process_ii control mode. */
static void kernel_process_ii(asig_st_reverb *self)
{
    int i, j, k, k2, ind, half;
    asig_sample val, x, x1, xind, frac, junction, inval, filt, amp1, amp2, b, f, sum_ref, feed, step, invp;
    asig_sample ref_amp_l[NUM_REFS];
    asig_sample ref_amp_r[NUM_REFS];
    asig_sample ref_buf[2];

    const asig_sample *in = self->input_stream->data;
    asig_sample inpos = self->inpos;

    if (self->revtime_stream == NULL)
    {
        feed = self->revtime;
    }
    else
    {
        feed = self->revtime_stream->data[0];
    }

    asig_sample freq = self->cutoff;

    if (inpos < 0.0)
    {
        inpos = 0.0;
    }
    else if (inpos > 1.0)
    {
        inpos = 1.0;
    }

    if (feed < 0.01)
    {
        feed = 0.01;
    }

    feed = WG_POW(100.0, -self->avg_time / feed);

    if (freq < 20.0)
    {
        freq = 20.0;
    }
    else if (freq > self->nyquist)
    {
        freq = self->nyquist;
    }

    if (freq != self->last_freq || inpos != self->last_inpos)
    {
        self->last_freq = freq;
        self->last_inpos = inpos;
        f = ((1.0 - inpos) * 0.3 + 0.7) * freq;
        b = 2.0 - WG_COS(WG_TWOPI * f / self->base.sr);
        self->damp[0] = (b - WG_SQRT(b * b - 1.0));
        f = (inpos * 0.3 + 0.7) * freq;
        b = 2.0 - WG_COS(WG_TWOPI * f / self->base.sr);
        self->damp[1] = (b - WG_SQRT(b * b - 1.0));
    }

    /* position of the source and first reflexions */
    amp1 = 1.0 - inpos;
    amp2 = inpos;
    half = (NUM_REFS - 1) / 2;

    if (inpos <= 0.5)
    {
        step = (0.5 - inpos) / half;
        ref_amp_l[half] = ref_amp_r[half] = 0.5;

        for (k = 0; k < half; k++)
        {
            k2 = NUM_REFS - 1 - k;
            ref_amp_r[k] = ref_amp_l[k2] = inpos + step * k;
            ref_amp_l[k] = ref_amp_r[k2] = 1.0 - ref_amp_r[k];
            ref_amp_r[k2] *= inpos + 0.5;
        }
    }
    else
    {
        invp = 1.0 - inpos;
        step = (0.5 - invp) / half;
        ref_amp_l[half] = ref_amp_r[half] = 0.5;

        for (k = 0; k < half; k++)
        {
            k2 = NUM_REFS - 1 - k;
            ref_amp_l[k] = ref_amp_r[k2] = invp + step * k;
            ref_amp_r[k] = ref_amp_l[k2] = 1.0 - ref_amp_l[k];
            ref_amp_l[k2] *= invp + 0.5;
        }
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->input_buffer[0][i] = in[i] * amp1;
        self->input_buffer[1][i] = in[i] * amp2;
        ref_buf[0] = ref_buf[1] = 0.0;

        for (k = 0; k < NUM_REFS; k++)
        {
            sum_ref = self->ref_buffer[k][self->ref_in_count[k]];
            self->ref_buffer[k][self->ref_in_count[k]] = in[i];
            self->ref_in_count[k]++;

            if (self->ref_in_count[k] == self->ref_size[k])
            {
                self->ref_in_count[k] = 0;
            }

            ref_buf[0] += sum_ref * ref_amp_l[k];
            ref_buf[1] += sum_ref * ref_amp_r[k];
        }

        for (k = 0; k < 2; k++)
        {
            inval = self->input_buffer[k][i] * 0.8 + self->input_buffer[1 - k][i] * 0.2 + ref_buf[k] * 0.1;
            junction = self->total_signal[k] * .25;
            self->total_signal[k] = ref_buf[k] * self->first_ref_gain;

            for (j = 0; j < 8; j++)
            {
                self->rnd_time[k][j] += self->rnd_time_inc[k][j];

                if (self->rnd_time[k][j] < 0.0)
                {
                    self->rnd_time[k][j] += 1.0;
                }
                else if (self->rnd_time[k][j] >= 1.0)
                {
                    self->rnd_time[k][j] -= 1.0;
                    self->rnd_old_value[k][j] = self->rnd_value[k][j];
                    self->rnd_value[k][j] = self->rnd_range[k][j] * asig_random_uniform(
                        self->random_state ? self->random_state : &self->seed
                    ) - self->rnd_half_range[k][j];
                    self->rnd_diff[k][j] = self->rnd_value[k][j] - self->rnd_old_value[k][j];
                }

                self->rnd[k][j] = self->rnd_old_value[k][j] + self->rnd_diff[k][j] * self->rnd_time[k][j];

                xind = self->in_count[k][j] - (self->delays[k][j] + self->rnd[k][j]);

                if (xind < 0)
                {
                    xind += self->size[k][j];
                }

                /* Bound an interpolation index at unusually short delay lengths. */
                if (xind <= -1.0 || xind >= self->size[k][j])
                {
                    xind = (asig_sample)fmod((double)xind, (double)self->size[k][j]);
                    if (xind < 0)
                    {
                        xind += self->size[k][j];
                    }
                }

                ind = (int)xind;
                frac = xind - ind;
                x = self->buffer[k][j][ind];
                x1 = self->buffer[k][j][ind + 1];
                val = x + (x1 - x) * frac;
                val *= feed;
                filt = val + (self->last_samples[k][j] - val) * self->damp[k];
                self->total_signal[k] += filt;

                self->buffer[k][j][self->in_count[k][j]] = inval + junction - self->last_samples[k][j];
                self->last_samples[k][j] = filt;

                if(self->in_count[k][j] == 0)
                {
                    self->buffer[k][j][self->size[k][j]] = self->buffer[k][j][0];
                }

                self->in_count[k][j]++;

                if (self->in_count[k][j] >= self->size[k][j])
                {
                    self->in_count[k][j] = 0;
                }
            }

            self->buffer_streams[i + k * self->base.bufsize] = self->total_signal[k] * 0.25;
        }
    }
}

/* Render the selected process_ai control mode. */
static void kernel_process_ai(asig_st_reverb *self)
{
    asig_sample val, x, x1, xind, frac, junction, inval, filt, amp1, amp2, b, f, sum_ref, inpos, feed, step, invp;
    asig_sample ref_amp_l[NUM_REFS];
    asig_sample ref_amp_r[NUM_REFS];
    asig_sample ref_buf[2];
    int i, j, k, k2, ind, half;

    const asig_sample *in = self->input_stream->data;
    asig_sample *pos = self->inpos_stream->data;

    if (self->revtime_stream == NULL)
    {
        feed = self->revtime;
    }
    else
    {
        feed = self->revtime_stream->data[0];
    }

    asig_sample freq = self->cutoff;

    if (feed < 0.01)
    {
        feed = 0.01;
    }

    feed = WG_POW(100.0, -self->avg_time / feed);

    if (freq < 20.0)
    {
        freq = 20.0;
    }
    else if (freq > self->nyquist)
    {
        freq = self->nyquist;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        inpos = pos[i];

        if (inpos < 0.0)
        {
            inpos = 0.0;
        }
        else if (inpos > 1.0)
        {
            inpos = 1.0;
        }

        if (freq != self->last_freq || inpos != self->last_inpos)
        {
            self->last_freq = freq;
            self->last_inpos = inpos;
            f = ((1.0 - inpos) * 0.3 + 0.7) * freq;
            b = 2.0 - WG_COS(WG_TWOPI * f / self->base.sr);
            self->damp[0] = (b - WG_SQRT(b * b - 1.0));
            f = (inpos * 0.3 + 0.7) * freq;
            b = 2.0 - WG_COS(WG_TWOPI * f / self->base.sr);
            self->damp[1] = (b - WG_SQRT(b * b - 1.0));
        }

        /* position of the source and first reflexions */
        amp1 = 1.0 - inpos;
        amp2 = inpos;
        half = (NUM_REFS - 1) / 2;

        if (inpos <= 0.5)
        {
            step = (0.5 - inpos) / half;
            ref_amp_l[half] = ref_amp_r[half] = 0.5;

            for (k = 0; k < half; k++)
            {
                k2 = NUM_REFS - 1 - k;
                ref_amp_r[k] = ref_amp_l[k2] = inpos + step * k;
                ref_amp_l[k] = ref_amp_r[k2] = 1.0 - ref_amp_r[k];
                ref_amp_r[k2] *= inpos + 0.5;
            }
        }
        else
        {
            invp = 1.0 - inpos;
            step = (0.5 - invp) / half;
            ref_amp_l[half] = ref_amp_r[half] = 0.5;

            for (k = 0; k < half; k++)
            {
                k2 = NUM_REFS - 1 - k;
                ref_amp_l[k] = ref_amp_r[k2] = invp + step * k;
                ref_amp_r[k] = ref_amp_l[k2] = 1.0 - ref_amp_l[k];
                ref_amp_l[k2] *= invp + 0.5;
            }
        }

        self->input_buffer[0][i] = in[i] * amp1;
        self->input_buffer[1][i] = in[i] * amp2;
        ref_buf[0] = ref_buf[1] = 0.0;

        for (k = 0; k < NUM_REFS; k++)
        {
            sum_ref = self->ref_buffer[k][self->ref_in_count[k]];
            self->ref_buffer[k][self->ref_in_count[k]] = in[i];
            self->ref_in_count[k]++;

            if (self->ref_in_count[k] == self->ref_size[k])
            {
                self->ref_in_count[k] = 0;
            }

            ref_buf[0] += sum_ref * ref_amp_l[k];
            ref_buf[1] += sum_ref * ref_amp_r[k];
        }

        for (k = 0; k < 2; k++)
        {
            inval = self->input_buffer[k][i] * 0.8 + self->input_buffer[1 - k][i] * 0.2 + ref_buf[k] * 0.1;
            junction = self->total_signal[k] * .25;
            self->total_signal[k] = ref_buf[k] * self->first_ref_gain;

            for (j = 0; j < 8; j++)
            {
                self->rnd_time[k][j] += self->rnd_time_inc[k][j];

                if (self->rnd_time[k][j] < 0.0)
                {
                    self->rnd_time[k][j] += 1.0;
                }
                else if (self->rnd_time[k][j] >= 1.0)
                {
                    self->rnd_time[k][j] -= 1.0;
                    self->rnd_old_value[k][j] = self->rnd_value[k][j];
                    self->rnd_value[k][j] = self->rnd_range[k][j] * asig_random_uniform(
                        self->random_state ? self->random_state : &self->seed
                    ) - self->rnd_half_range[k][j];
                    self->rnd_diff[k][j] = self->rnd_value[k][j] - self->rnd_old_value[k][j];
                }

                self->rnd[k][j] = self->rnd_old_value[k][j] + self->rnd_diff[k][j] * self->rnd_time[k][j];

                xind = self->in_count[k][j] - (self->delays[k][j] + self->rnd[k][j]);

                if (xind < 0)
                {
                    xind += self->size[k][j];
                }

                /* Bound an interpolation index at unusually short delay lengths. */
                if (xind <= -1.0 || xind >= self->size[k][j])
                {
                    xind = (asig_sample)fmod((double)xind, (double)self->size[k][j]);
                    if (xind < 0)
                    {
                        xind += self->size[k][j];
                    }
                }

                ind = (int)xind;
                frac = xind - ind;
                x = self->buffer[k][j][ind];
                x1 = self->buffer[k][j][ind + 1];
                val = x + (x1 - x) * frac;
                val *= feed;
                filt = val + (self->last_samples[k][j] - val) * self->damp[k];
                self->total_signal[k] += filt;

                self->buffer[k][j][self->in_count[k][j]] = inval + junction - self->last_samples[k][j];
                self->last_samples[k][j] = filt;

                if(self->in_count[k][j] == 0)
                {
                    self->buffer[k][j][self->size[k][j]] = self->buffer[k][j][0];
                }

                self->in_count[k][j]++;

                if (self->in_count[k][j] >= self->size[k][j])
                {
                    self->in_count[k][j] = 0;
                }
            }

            self->buffer_streams[i + k * self->base.bufsize] = self->total_signal[k] * 0.25;
        }
    }
}

/* Render the selected process_ia control mode. */
static void kernel_process_ia(asig_st_reverb *self)
{
    asig_sample val, x, x1, xind, frac, junction, inval, filt, amp1, amp2, b, f, sum_ref, feed, freq, step, invp;
    asig_sample ref_amp_l[NUM_REFS];
    asig_sample ref_amp_r[NUM_REFS];
    asig_sample ref_buf[2];
    int i, j, k, k2, ind, half;

    const asig_sample *in = self->input_stream->data;
    asig_sample inpos = self->inpos;

    if (self->revtime_stream == NULL)
    {
        feed = self->revtime;
    }
    else
    {
        feed = self->revtime_stream->data[0];
    }

    asig_sample *fr = self->cutoff_stream->data;

    if (inpos < 0.0)
    {
        inpos = 0.0;
    }
    else if (inpos > 1.0)
    {
        inpos = 1.0;
    }

    if (feed < 0.01)
    {
        feed = 0.01;
    }

    feed = WG_POW(100.0, -self->avg_time / feed);

    /* position of the source and first reflexions */
    amp1 = 1.0 - inpos;
    amp2 = inpos;
    half = (NUM_REFS - 1) / 2;

    if (inpos <= 0.5)
    {
        step = (0.5 - inpos) / half;
        ref_amp_l[half] = ref_amp_r[half] = 0.5;

        for (k = 0; k < half; k++)
        {
            k2 = NUM_REFS - 1 - k;
            ref_amp_r[k] = ref_amp_l[k2] = inpos + step * k;
            ref_amp_l[k] = ref_amp_r[k2] = 1.0 - ref_amp_r[k];
            ref_amp_r[k2] *= inpos + 0.5;
        }
    }
    else
    {
        invp = 1.0 - inpos;
        step = (0.5 - invp) / half;
        ref_amp_l[half] = ref_amp_r[half] = 0.5;

        for (k = 0; k < half; k++)
        {
            k2 = NUM_REFS - 1 - k;
            ref_amp_l[k] = ref_amp_r[k2] = invp + step * k;
            ref_amp_r[k] = ref_amp_l[k2] = 1.0 - ref_amp_l[k];
            ref_amp_l[k2] *= invp + 0.5;
        }
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        freq = fr[i];

        if (freq < 20.0)
        {
            freq = 20.0;
        }
        else if (freq > self->nyquist)
        {
            freq = self->nyquist;
        }

        if (freq != self->last_freq || inpos != self->last_inpos)
        {
            self->last_freq = freq;
            self->last_inpos = inpos;
            f = ((1.0 - inpos) * 0.3 + 0.7) * freq;
            b = 2.0 - WG_COS(WG_TWOPI * f / self->base.sr);
            self->damp[0] = (b - WG_SQRT(b * b - 1.0));
            f = (inpos * 0.3 + 0.7) * freq;
            b = 2.0 - WG_COS(WG_TWOPI * f / self->base.sr);
            self->damp[1] = (b - WG_SQRT(b * b - 1.0));
        }

        self->input_buffer[0][i] = in[i] * amp1;
        self->input_buffer[1][i] = in[i] * amp2;
        ref_buf[0] = ref_buf[1] = 0.0;

        for (k = 0; k < NUM_REFS; k++)
        {
            sum_ref = self->ref_buffer[k][self->ref_in_count[k]];
            self->ref_buffer[k][self->ref_in_count[k]] = in[i];
            self->ref_in_count[k]++;

            if (self->ref_in_count[k] == self->ref_size[k])
            {
                self->ref_in_count[k] = 0;
            }

            ref_buf[0] += sum_ref * ref_amp_l[k];
            ref_buf[1] += sum_ref * ref_amp_r[k];
        }

        for (k = 0; k < 2; k++)
        {
            inval = self->input_buffer[k][i] * 0.8 + self->input_buffer[1 - k][i] * 0.2 + ref_buf[k] * 0.1;
            junction = self->total_signal[k] * .25;
            self->total_signal[k] = ref_buf[k] * self->first_ref_gain;

            for (j = 0; j < 8; j++)
            {
                self->rnd_time[k][j] += self->rnd_time_inc[k][j];

                if (self->rnd_time[k][j] < 0.0)
                {
                    self->rnd_time[k][j] += 1.0;
                }
                else if (self->rnd_time[k][j] >= 1.0)
                {
                    self->rnd_time[k][j] -= 1.0;
                    self->rnd_old_value[k][j] = self->rnd_value[k][j];
                    self->rnd_value[k][j] = self->rnd_range[k][j] * asig_random_uniform(
                        self->random_state ? self->random_state : &self->seed
                    ) - self->rnd_half_range[k][j];
                    self->rnd_diff[k][j] = self->rnd_value[k][j] - self->rnd_old_value[k][j];
                }

                self->rnd[k][j] = self->rnd_old_value[k][j] + self->rnd_diff[k][j] * self->rnd_time[k][j];

                xind = self->in_count[k][j] - (self->delays[k][j] + self->rnd[k][j]);

                if (xind < 0)
                {
                    xind += self->size[k][j];
                }

                /* Bound an interpolation index at unusually short delay lengths. */
                if (xind <= -1.0 || xind >= self->size[k][j])
                {
                    xind = (asig_sample)fmod((double)xind, (double)self->size[k][j]);
                    if (xind < 0)
                    {
                        xind += self->size[k][j];
                    }
                }

                ind = (int)xind;
                frac = xind - ind;
                x = self->buffer[k][j][ind];
                x1 = self->buffer[k][j][ind + 1];
                val = x + (x1 - x) * frac;
                val *= feed;
                filt = val + (self->last_samples[k][j] - val) * self->damp[k];
                self->total_signal[k] += filt;

                self->buffer[k][j][self->in_count[k][j]] = inval + junction - self->last_samples[k][j];
                self->last_samples[k][j] = filt;

                if(self->in_count[k][j] == 0)
                {
                    self->buffer[k][j][self->size[k][j]] = self->buffer[k][j][0];
                }

                self->in_count[k][j]++;

                if (self->in_count[k][j] >= self->size[k][j])
                {
                    self->in_count[k][j] = 0;
                }
            }

            self->buffer_streams[i + k * self->base.bufsize] = self->total_signal[k] * 0.25;
        }
    }
}

/* Render the selected process_aa control mode. */
static void kernel_process_aa(asig_st_reverb *self)
{
    asig_sample val, x, x1, xind, frac, junction, inval, filt, amp1, amp2, b, f, sum_ref, inpos, feed, freq, step, invp;
    asig_sample ref_amp_l[NUM_REFS];
    asig_sample ref_amp_r[NUM_REFS];
    asig_sample ref_buf[2];
    int i, j, k, k2, ind, half;

    const asig_sample *in = self->input_stream->data;
    asig_sample *pos = self->inpos_stream->data;

    if (self->revtime_stream == NULL)
    {
        feed = self->revtime;
    }
    else
    {
        feed = self->revtime_stream->data[0];
    }

    asig_sample *fr = self->cutoff_stream->data;

    if (feed < 0.01)
    {
        feed = 0.01;
    }

    feed = WG_POW(100.0, -self->avg_time / feed);

    for (i = 0; i < self->base.bufsize; i++)
    {
        inpos = pos[i];
        freq = fr[i];

        if (inpos < 0.0)
        {
            inpos = 0.0;
        }
        else if (inpos > 1.0)
        {
            inpos = 1.0;
        }

        if (freq < 20.0)
        {
            freq = 20.0;
        }
        else if (freq > self->nyquist)
        {
            freq = self->nyquist;
        }

        if (freq != self->last_freq || inpos != self->last_inpos)
        {
            self->last_freq = freq;
            self->last_inpos = inpos;
            f = ((1.0 - inpos) * 0.3 + 0.7) * freq;
            b = 2.0 - WG_COS(WG_TWOPI * f / self->base.sr);
            self->damp[0] = (b - WG_SQRT(b * b - 1.0));
            f = (inpos * 0.3 + 0.7) * freq;
            b = 2.0 - WG_COS(WG_TWOPI * f / self->base.sr);
            self->damp[1] = (b - WG_SQRT(b * b - 1.0));
        }

        /* position of the source and first reflexions */
        amp1 = 1.0 - inpos;
        amp2 = inpos;
        half = (NUM_REFS - 1) / 2;

        if (inpos <= 0.5)
        {
            step = (0.5 - inpos) / half;
            ref_amp_l[half] = ref_amp_r[half] = 0.5;

            for (k = 0; k < half; k++)
            {
                k2 = NUM_REFS - 1 - k;
                ref_amp_r[k] = ref_amp_l[k2] = inpos + step * k;
                ref_amp_l[k] = ref_amp_r[k2] = 1.0 - ref_amp_r[k];
                ref_amp_r[k2] *= inpos + 0.5;
            }
        }
        else
        {
            invp = 1.0 - inpos;
            step = (0.5 - invp) / half;
            ref_amp_l[half] = ref_amp_r[half] = 0.5;

            for (k = 0; k < half; k++)
            {
                k2 = NUM_REFS - 1 - k;
                ref_amp_l[k] = ref_amp_r[k2] = invp + step * k;
                ref_amp_r[k] = ref_amp_l[k2] = 1.0 - ref_amp_l[k];
                ref_amp_l[k2] *= invp + 0.5;
            }
        }

        self->input_buffer[0][i] = in[i] * amp1;
        self->input_buffer[1][i] = in[i] * amp2;
        ref_buf[0] = ref_buf[1] = 0.0;

        for (k = 0; k < NUM_REFS; k++)
        {
            sum_ref = self->ref_buffer[k][self->ref_in_count[k]];
            self->ref_buffer[k][self->ref_in_count[k]] = in[i];
            self->ref_in_count[k]++;

            if (self->ref_in_count[k] == self->ref_size[k])
            {
                self->ref_in_count[k] = 0;
            }

            ref_buf[0] += sum_ref * ref_amp_l[k];
            ref_buf[1] += sum_ref * ref_amp_r[k];
        }

        for (k = 0; k < 2; k++)
        {
            inval = self->input_buffer[k][i] * 0.8 + self->input_buffer[1 - k][i] * 0.2 + ref_buf[k] * 0.1;
            junction = self->total_signal[k] * .25;
            self->total_signal[k] = ref_buf[k] * self->first_ref_gain;

            for (j = 0; j < 8; j++)
            {
                self->rnd_time[k][j] += self->rnd_time_inc[k][j];

                if (self->rnd_time[k][j] < 0.0)
                {
                    self->rnd_time[k][j] += 1.0;
                }
                else if (self->rnd_time[k][j] >= 1.0)
                {
                    self->rnd_time[k][j] -= 1.0;
                    self->rnd_old_value[k][j] = self->rnd_value[k][j];
                    self->rnd_value[k][j] = self->rnd_range[k][j] * asig_random_uniform(
                        self->random_state ? self->random_state : &self->seed
                    ) - self->rnd_half_range[k][j];
                    self->rnd_diff[k][j] = self->rnd_value[k][j] - self->rnd_old_value[k][j];
                }

                self->rnd[k][j] = self->rnd_old_value[k][j] + self->rnd_diff[k][j] * self->rnd_time[k][j];

                xind = self->in_count[k][j] - (self->delays[k][j] + self->rnd[k][j]);

                if (xind < 0)
                {
                    xind += self->size[k][j];
                }

                /* Bound an interpolation index at unusually short delay lengths. */
                if (xind <= -1.0 || xind >= self->size[k][j])
                {
                    xind = (asig_sample)fmod((double)xind, (double)self->size[k][j]);
                    if (xind < 0)
                    {
                        xind += self->size[k][j];
                    }
                }

                ind = (int)xind;
                frac = xind - ind;
                x = self->buffer[k][j][ind];
                x1 = self->buffer[k][j][ind + 1];
                val = x + (x1 - x) * frac;
                val *= feed;
                filt = val + (self->last_samples[k][j] - val) * self->damp[k];
                self->total_signal[k] += filt;

                self->buffer[k][j][self->in_count[k][j]] = inval + junction - self->last_samples[k][j];
                self->last_samples[k][j] = filt;

                if(self->in_count[k][j] == 0)
                {
                    self->buffer[k][j][self->size[k][j]] = self->buffer[k][j][0];
                }

                self->in_count[k][j]++;

                if (self->in_count[k][j] >= self->size[k][j])
                {
                    self->in_count[k][j] = 0;
                }
            }

            self->buffer_streams[i + k * self->base.bufsize] = self->total_signal[k] * 0.25;
        }
    }
}

/* Render the selected mix_i control mode. */
static void kernel_mix_i(asig_st_reverb *self)
{
    int i, k;
    asig_sample val;

    asig_sample mix = self->mix;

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
        for (k = 0; k < 2; k++)
        {
            val = self->input_buffer[k][i] + (self->buffer_streams[i + k * self->base.bufsize] - self->input_buffer[k][i]) * mix;
            self->buffer_streams[i + k * self->base.bufsize] = val;
        }
    }
}

/* Render the selected mix_a control mode. */
static void kernel_mix_a(asig_st_reverb *self)
{
    int i, k;
    asig_sample mix, val;

    const asig_sample *mi = self->mix_stream->data;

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

        for (k = 0; k < 2; k++)
        {
            val = self->input_buffer[k][i] + (self->buffer_streams[i + k * self->base.bufsize] - self->input_buffer[k][i]) * mix;
            self->buffer_streams[i + k * self->base.bufsize] = val;
        }
    }
}

/* Select numerical kernels once after a control connection changes. */
static void select_process(asig_st_reverb *self)
{
    if (self->inpos_stream)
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
    asig_st_reverb_process(object);
}

asig_status asig_st_reverb_init(asig_st_reverb *self, double sample_rate, int frames, const asig_allocator *allocator)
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

    asig_status status = asig_multi_output_init(&self->base, sample_rate, frames, 2, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->seed = 1;
    self->inpos = 0.5;
    self->revtime = 0.5;
    self->cutoff = 5000.0;
    self->mix = 0.5;
    self->last_inpos = -1;
    self->nyquist = sample_rate * .49;
    self->srfac = sample_rate / 44100.0;
    self->first_ref_gain = WG_POW(10.0, (asig_sample)-3.0 * .05);
    self->buffer_streams = self->base.samples;
    int i, k, din;
    long maxsize;
    self->avg_time = 0.0;

    for (k = 0; k < 2; k++)
    {
        din = k * 3;

        for (i = 0; i < 8; i++)
        {
            self->in_count[k][i] = 0;
            self->last_samples[k][i] = 0.0;
            self->rnd[k][i] = self->rnd_value[k][i] = self->rnd_old_value[k][i] = self->rnd_diff[k][i] = 0.0;
            self->rnd_time[k][i] = 1.0;
            self->rnd_time_inc[k][i] = reverb_params[i][2] * random_scaling / self->base.sr;
            self->rnd_range[k][i] = reverb_params[i][1] * random_scaling * self->base.sr;
            self->rnd_half_range[k][i] = self->rnd_range[k][i] * 0.5;
            self->delays[k][i] = reverb_params[i][din] * self->srfac * 1.0;
            self->avg_time += self->delays[k][i] / self->base.sr;
            self->size[k][i] = reverb_params[i][din] * self->srfac * 1.0 + (int)(reverb_params[i][1] * self->base.sr + 0.5);
            maxsize = reverb_params[i][din] * self->srfac * 4.0 + (int)(reverb_params[i][1] * self->base.sr + 0.5);
            if (self->size[k][i] < 1 || maxsize < 1 || maxsize >= INT_MAX)
            {
                goto invalid;
            }

            self->storage_samples += (size_t)maxsize + 1;
        }
    }

    self->avg_time /= 16.0;

    for (k = 0; k < NUM_REFS; k++)
    {
        self->ref_in_count[k] = 0;
        self->ref_size[k] = (int)(first_ref_delays[k] * self->srfac * 1.0 + 0.5);
        maxsize = (int)(first_ref_delays[k] * self->srfac * 4.0 + 0.5);
        if (self->ref_size[k] < 1 || first_ref_delays[k] * self->srfac * .25 + .5 < 1 ||
            maxsize < 1 || maxsize >= INT_MAX)
        {
            goto invalid;
        }

        self->storage_samples += (size_t)maxsize + 1;
    }

    self->storage_samples += (size_t)frames * 2;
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
        asig_st_reverb_destroy(self);
        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->storage, 0, self->storage_samples * sizeof(asig_sample));
    asig_sample *cursor = self->storage;
    for (k = 0; k < 2; k++)
    {
        din = k * 3;
        for (i = 0; i < 8; i++)
        {
            maxsize = reverb_params[i][din] * self->srfac * 4.0 + (int)(reverb_params[i][1] * sample_rate + .5);
            self->buffer[k][i] = cursor;
            cursor += maxsize + 1;
        }
    }

    for (k = 0; k < NUM_REFS; k++)
    {
        maxsize = (int)(first_ref_delays[k] * self->srfac * 4.0 + .5);
        self->ref_buffer[k] = cursor;
        cursor += maxsize + 1;
    }

    self->input_buffer[0] = cursor;
    self->input_buffer[1] = cursor + frames;
    select_process(self);

    return ASIG_OK;

invalid:
    asig_st_reverb_destroy(self);

    return ASIG_INVALID_ARGUMENT;
}

asig_status asig_st_reverb_init_from_server(
    asig_st_reverb *self,
    const asig_server *server,
    const asig_allocator *allocator
)
{
    return asig_st_reverb_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size( server ) : 0,
        allocator
    );
}

void asig_st_reverb_destroy(asig_st_reverb *self)
{
    if (!self)
    {
        return;
    }

    if (self->storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->storage);
    }

    asig_multi_output_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_st_reverb_process(asig_st_reverb *self)
{
    if (!self->input_stream)
    {
        memset(self->base.samples, 0, (size_t)self->base.bufsize * 2 * sizeof(asig_sample));
        return;
    }

    self->process(self);
    self->mix_process(self);
}

void asig_st_reverb_reset(asig_st_reverb *self)
{
    int i, j, k, maxsize;

    for (k = 0; k < 2; k++)
    {
        for (i = 0; i < 8; i++)
        {
            self->in_count[k][i] = 0;
            self->last_samples[k][i] = 0.0;

            for (j = 0; j < self->size[k][i]; j++)
            {
                self->buffer[k][i][j] = 0.;
            }
        }
    }

    for (k = 0; k < NUM_REFS; k++)
    {
        self->ref_in_count[k] = 0;
        maxsize = (int)(first_ref_delays[k] * self->srfac * 4.0 + 0.5);

        for (i = 0; i < (maxsize + 1); i++)
        {
            self->ref_buffer[k][i] = 0.0;
        }
    }

    for (k = 0; k < 2; k++)
    {
        for (i = 0; i < self->base.bufsize; i++)
        {
            self->input_buffer[k][i] = 0.0;
        }
    }

    for (i = 0; i < (2 * self->base.bufsize); i++)
    {
        self->buffer_streams[i] = 0.0;
    }

    self->total_signal[0] = self->total_signal[1] = 0.0;
}

asig_status asig_st_reverb_set_input(asig_st_reverb *self, double value, const asig_stream *source)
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

asig_status asig_st_reverb_set_inpos(asig_st_reverb *self, double value, const asig_stream *source)
{
    if (!self || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->inpos = value;
    self->inpos_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_st_reverb_set_revtime(asig_st_reverb *self, double value, const asig_stream *source)
{
    if (!self || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->revtime = value;
    self->revtime_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_st_reverb_set_cutoff(asig_st_reverb *self, double value, const asig_stream *source)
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

asig_status asig_st_reverb_set_mix(asig_st_reverb *self, double value, const asig_stream *source)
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

void asig_st_reverb_set_random_state(asig_st_reverb *self, uint32_t *state)
{
    self->random_state = state;
}

asig_status asig_st_reverb_set_room_size(asig_st_reverb *self, asig_sample room_size)
{
    if (!self || !isfinite(room_size))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    int i, j, k, din;
    long maxsize;
    if (room_size < 0.25)
    {
        room_size = 0.25;
    }
    else if (room_size > 4.0)
    {
        room_size = 4.0;
    }

    self->avg_time = 0.0;

    for (k = 0; k < 2; k++)
    {
        din = k * 3;

        for (i = 0; i < 8; i++)
        {
            self->in_count[k][i] = 0;
            self->last_samples[k][i] = 0.0;
            self->rnd[k][i] = self->rnd_value[k][i] = self->rnd_old_value[k][i] = self->rnd_diff[k][i] = 0.0;
            self->rnd_time[k][i] = 1.0;
            self->delays[k][i] = reverb_params[i][din] * self->srfac * room_size;
            self->avg_time += self->delays[k][i] / self->base.sr;
            self->size[k][i] = reverb_params[i][din] * self->srfac * room_size + (int)(reverb_params[i][1] * self->base.sr + 0.5);
            maxsize = reverb_params[i][din] * self->srfac * 2 + (int)(reverb_params[i][1] * self->base.sr + 0.5);

            for (j = 0; j < (maxsize + 1); j++)
            {
                self->buffer[k][i][j] = 0.;
            }
        }
    }

    self->avg_time /= 16.0;

    for (k = 0; k < NUM_REFS; k++)
    {
        self->ref_in_count[k] = 0;
        self->ref_size[k] = (int)(first_ref_delays[k] * self->srfac * room_size + 0.5);
        maxsize = (int)(first_ref_delays[k] * self->srfac * 2 + 0.5);

        for (i = 0; i < (maxsize + 1); i++)
        {
            self->ref_buffer[k][i] = 0.0;
        }
    }

    return ASIG_OK;
}

asig_status asig_st_reverb_set_first_ref_gain(asig_st_reverb *self, asig_sample decibels)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->first_ref_gain = WG_POW(10.0, decibels * .05);

    return ASIG_OK;
}
