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

#include "beater.h"

#include <limits.h>
#include <math.h>
#include <string.h>

static asig_sample beater_define_accent(asig_beater *self, int n)
{
    if (n == 1)
    {
        return (asig_sample)((asig_random_next(self->random_state) % 15) + 112) / 127.; // 112 -> 127
    }

    else if (n == 2)
    {
        return (asig_sample)((asig_random_next(self->random_state) % 20) + 70) / 127.; // 70 -> 90
    }

    else if (n == 3)
    {
        return (asig_sample)((asig_random_next(self->random_state) % 20) + 40) / 127.; // 40 -> 60
    }

    else
    {
        return 0.5;
    }

}

static void beater_restore(asig_beater *self)
{
    int i;
    self->fill_end = 0;

    for (i = 0; i < self->taps; i++)
    {
        self->accent_table[i] = self->tmp_accent_table[i];
        self->sequence[i] = self->tmp_sequence[i];
        self->durations[i] = self->tmp_durations[i];
    }
}

static void beater_make_table(asig_beater *self, int fill)
{
    short i;
    short len;
    int w1, w2, w3;

    if (fill == 0)
    {
        self->last_taps = self->taps;
        w1 = self->last_weight1 = self->weight1;
        w2 = self->last_weight2 = self->weight2;
        w3 = self->last_weight3 = self->weight3;
        self->new_flag = 0;
    }
    else
    {
        w1 = self->weight1 + 20;
        w2 = self->weight2 + 20;
        w3 = self->weight3 + 20;
        self->fill_start = 0;
        self->fill_end = 1;

        for (i = 0; i < self->taps; i++)
        {
            self->tmp_accent_table[i] = self->accent_table[i];
            self->tmp_sequence[i] = self->sequence[i];
            self->tmp_durations[i] = self->durations[i];
        }
    }

    if ((self->taps % 7) == 0)
    {
        len = 7;

        for (i = 0; i < self->taps; i++)
        {
            if ((i % len) == 4  || (i % len) == 2)
            {
                self->tap_prob[i] = w2;
                self->accent_table[i] = beater_define_accent(self, 2);
            }
            else if ((i % len) == 0)
            {
                self->tap_prob[i] = w1;
                self->accent_table[i] = beater_define_accent(self, 1);
            }
            else
            {
                self->tap_prob[i] = w3;
                self->accent_table[i] = beater_define_accent(self, 3);
            }
        }
    }
    else if ((self->taps % 6) == 0)
    {
        len = 6;

        for (i = 0; i < self->taps; i++)
        {
            if ((i % len) == 3)
            {
                self->tap_prob[i] = w2;
                self->accent_table[i] = beater_define_accent(self, 2);
            }
            else if ((i % len) == 0)
            {
                self->tap_prob[i] = w1;
                self->accent_table[i] = beater_define_accent(self, 1);
            }
            else
            {
                self->tap_prob[i] = w3;
                self->accent_table[i] = beater_define_accent(self, 3);
            }
        }
    }
    else if ((self->taps % 5) == 0)
    {
        len = 5;

        for (i = 0; i < self->taps; i++)
        {
            if ((i % len) == 3)
            {
                self->tap_prob[i] = w2;
                self->accent_table[i] = beater_define_accent(self, 2);
            }
            else if ((i % len) == 0)
            {
                self->tap_prob[i] = w1;
                self->accent_table[i] = beater_define_accent(self, 1);
            }
            else
            {
                self->tap_prob[i] = w3;
                self->accent_table[i] = beater_define_accent(self, 3);
            }
        }
    }
    else if ((self->taps % 4) == 0)
    {
        len = 4;

        for (i = 0; i < self->taps; i++)
        {
            if ((i % len) == 2)
            {
                self->tap_prob[i] = w2;
                self->accent_table[i] = beater_define_accent(self, 2);
            }
            else if ((i % len) == 0)
            {
                self->tap_prob[i] = w1;
                self->accent_table[i] = beater_define_accent(self, 1);
            }
            else
            {
                self->tap_prob[i] = w3;
                self->accent_table[i] = beater_define_accent(self, 3);
            }
        }
    }
    else if ((self->taps % 3) == 0)
    {
        len = 3;

        for (i = 0; i < self->taps; i++)
        {
            if ((i % len) == 0)
            {
                self->tap_prob[i] = w1;
                self->accent_table[i] = beater_define_accent(self, 1);
            }
            else
            {
                self->tap_prob[i] = w3;
                self->accent_table[i] = beater_define_accent(self, 3);
            }
        }
    }
    else if ((self->taps % 2) == 0)
    {
        len = 2;

        for (i = 0; i < self->taps; i++)
        {
            if ((i % len) == 0)
            {
                self->tap_prob[i] = w1;
                self->accent_table[i] = beater_define_accent(self, 1);
            }
            else
            {
                self->tap_prob[i] = w3;
                self->accent_table[i] = beater_define_accent(self, 3);
            }
        }
    }
}

static void beater_make_sequence(asig_beater *self)
{
    short i, j;

    j = 0;

    for (i = 0; i < self->taps; i++)
    {
        if ((int)(asig_random_next(self->random_state) % 100) < self->tap_prob[i])
        {
            self->sequence[i] = 1;
            self->tap_list[j++] = i;
        }
        else
        {
            self->sequence[i] = 0;
        }

    }

    self->tap_length = j;
}

static void beater_calculate_durations(asig_beater *self)
{
    int i;

    if (self->tap_length == 0)
    {
        return;
    }

    for (i = 0; i < (self->tap_length - 1); i++)
    {
        self->durations[self->tap_list[i]] = (self->tap_list[i + 1] - self->tap_list[i]) * self->tap_dur - 0.005;
    }

    self->durations[self->tap_list[self->tap_length - 1]] = (self->last_taps - self->tap_list[self->tap_length - 1] + self->tap_list[0]) * self->tap_dur - 0.005;
}

static void beater_make_preset_active(asig_beater *self, int n)
{
    int i, j, len;

    self->pre_call = -1;
    if (n < 0 || n >= 32)
    {
        return;
    }

    len = self->preset[n][0];
    if (len < 1 || len > 64)
    {
        return;
    }

    if (len != self->taps)
    {
        self->taps = len;
        beater_make_table(self, 0);
    }

    j = 0;

    for (i = 0; i < self->taps; i++)
    {
        self->sequence[i] = self->preset[n][i + 1];

        if (self->sequence[i] == 1)
        {
            self->tap_list[j++] = i;
        }

    }

    self->tap_length = j;
}

static void beater_generate_i(asig_beater *self)
{
    int i, j;
    double tm;

    tm = self->time;

    self->tap_dur = (asig_sample)tm;
    beater_calculate_durations(self);

    if (self->current_time == -1.0)
    {
        self->current_time = tm;
    }

    for (i = 0; i < (self->poly * self->base.bufsize); i++)
    {
        self->buffer_streams[i] = self->end_buffer_streams[i] = 0.0;
    }

    if (self->to_stop)
    {
        asig_stream_stop(&self->base.stream);
        self->to_stop = 0;
        return;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->tap_buffer_streams[i + self->voice_count * self->base.bufsize] = (asig_sample)self->current_tap;

        for (j = 0; j < self->poly; j++)
        {
            self->amp_buffer_streams[i + j * self->base.bufsize] = self->amplitudes[j];
        }

        self->dur_buffer_streams[i + self->voice_count * self->base.bufsize] = self->durations[self->tap_count];

        if (self->current_time >= tm)
        {
            self->current_time -= tm;

            if (self->tap_count == (self->last_taps - 2))
            {
                self->end_buffer_streams[i + self->voice_count * self->base.bufsize] = 1.0;
            }

            if (self->sequence[self->tap_count] == 1)
            {
                self->current_tap = self->tap_count;
                self->amplitudes[self->voice_count] = self->accent_table[self->tap_count];
                self->buffer_streams[i + self->voice_count++ * self->base.bufsize] = 1.0;

                if (self->voice_count == self->poly)
                {
                    self->voice_count = 0;
                }

            }

            self->tap_count++;

            if (self->tap_count >= self->last_taps)
            {
                self->tap_count = 0;

                if (self->fill_start == 1)
                {
                    beater_make_table(self, 1);
                    beater_make_sequence(self);
                }
                else if (self->fill_end == 1 && self->new_flag == 1)
                {
                    beater_restore(self);
                    beater_make_table(self, 0);
                    beater_make_sequence(self);
                }
                else if (self->fill_end == 1 && self->pre_call != -1)
                {
                    beater_restore(self);
                    beater_make_preset_active(self, self->pre_call);
                }
                else if (self->fill_end == 1)
                {
                    beater_restore(self);
                }
                else if (self->pre_call != -1)
                {
                    beater_make_preset_active(self, self->pre_call);
                }
                else if (self->last_taps != self->taps || self->last_weight1 != self->weight1 ||
                         self->last_weight2 != self->weight2 || self->last_weight3 != self->weight3 ||
                         self->new_flag == 1)
                {
                    beater_make_table(self, 0);
                    beater_make_sequence(self);
                }

                if (self->onlyonce)
                {
                    self->to_stop = 1;
                    return;
                }
            }
        }

        self->current_time += self->sample_to_sec;
    }
}

static void beater_generate_a(asig_beater *self)
{
    double tm;
    int i, j;

    const asig_sample *time = self->time_stream->data;

    if (!isfinite(time[0]) || time[0] <= 0)
    {
        memset(self->buffer_streams, 0, (size_t)self->poly * self->base.bufsize * sizeof(asig_sample));
        memset(self->end_buffer_streams, 0, (size_t)self->poly * self->base.bufsize * sizeof(asig_sample));
        if (self->to_stop)
        {
            asig_stream_stop(&self->base.stream);
            self->to_stop = 0;
        }

        return;
    }

    self->tap_dur = time[0];
    beater_calculate_durations(self);

    if (self->current_time == -1.0)
    {
        self->current_time = (double)time[0];
    }

    for (i = 0; i < (self->poly * self->base.bufsize); i++)
    {
        self->buffer_streams[i] = self->end_buffer_streams[i] = 0.0;
    }

    if (self->to_stop)
    {
        asig_stream_stop(&self->base.stream);
        self->to_stop = 0;
        return;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        tm = (double)time[i];
        if (!isfinite(tm) || tm <= 0)
        {
            continue;
        }

        self->tap_buffer_streams[i + self->voice_count * self->base.bufsize] = (asig_sample)self->current_tap;

        for (j = 0; j < self->poly; j++)
        {
            self->amp_buffer_streams[i + j * self->base.bufsize] = self->amplitudes[j];
        }

        self->dur_buffer_streams[i + self->voice_count * self->base.bufsize] = self->durations[self->tap_count];

        if (self->current_time >= tm)
        {
            self->current_time -= tm;

            if (self->tap_count == (self->last_taps - 2))
            {
                self->end_buffer_streams[i + self->voice_count * self->base.bufsize] = 1.0;
            }

            if (self->sequence[self->tap_count] == 1)
            {
                self->current_tap = self->tap_count;
                self->amplitudes[self->voice_count] = self->accent_table[self->tap_count];
                self->buffer_streams[i + self->voice_count++ * self->base.bufsize] = 1.0;

                if (self->voice_count == self->poly)
                {
                    self->voice_count = 0;
                }

            }

            self->tap_count++;

            if (self->tap_count >= self->last_taps)
            {
                self->tap_count = 0;

                if (self->fill_start == 1)
                {
                    beater_make_table(self, 1);
                    beater_make_sequence(self);
                }
                else if (self->fill_end == 1 && self->new_flag == 1)
                {
                    beater_restore(self);
                    beater_make_table(self, 0);
                    beater_make_sequence(self);
                }
                else if (self->fill_end == 1 && self->pre_call != -1)
                {
                    beater_restore(self);
                    beater_make_preset_active(self, self->pre_call);
                }
                else if (self->fill_end == 1)
                {
                    beater_restore(self);
                }
                else if (self->pre_call != -1)
                {
                    beater_make_preset_active(self, self->pre_call);
                }
                else if (self->last_taps != self->taps || self->last_weight1 != self->weight1 ||
                         self->last_weight2 != self->weight2 || self->last_weight3 != self->weight3 ||
                         self->new_flag == 1)
                {
                    self->tap_dur = time[i];
                    beater_make_table(self, 0);
                    beater_make_sequence(self);
                }

                if (self->onlyonce)
                {
                    self->to_stop = 1;
                    return;
                }
            }
        }

        self->current_time += self->sample_to_sec;
    }
}

static void select_kernel(asig_beater *self)
{
    self->kernel = self->time_stream ? beater_generate_a : beater_generate_i;
}

void asig_beater_process(asig_beater *self)
{
    self->kernel(self);
}

static void process_callback(void *object)
{
    asig_beater_process(object);
}

void asig_beater_destroy(asig_beater *self)
{
    if (!self)
    {
        return;
    }

    if (self->amplitudes)
    {
        self->base.allocator.free(self->base.allocator.context, self->amplitudes);
    }

    asig_multi_output_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_beater_set_time(asig_beater *self, double value, const asig_stream *source)
{
    if (!self || !self->base.samples || (source ? !asig_stream_is_valid(source, self->base.bufsize) : (!isfinite(value) || value <= 0)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->time = value;
    self->time_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

const asig_stream *asig_beater_get_output(const asig_beater *self, int component, int channel)
{
    if (!self || component < 0 || component >= 5 || channel < 0 || channel >= self->poly)
    {
        return NULL;
    }

    return asig_multi_output_get_output(&self->base, (size_t)component * self->poly + channel);
}

void asig_beater_reset(asig_beater *self)
{
    self->current_time = -1;
    self->voice_count = 0;
    self->tap_count = 0;
    self->current_tap = 0;
}

void asig_beater_set_onlyonce(asig_beater *self, int value)
{
    self->onlyonce = value != 0;
}

void asig_beater_set_random_state(asig_beater *self, uint32_t *state)
{
    self->random_state = state ? state : &self->random_seed;
    beater_make_table(self, 0);
    beater_make_sequence(self);
}

asig_status asig_beater_set_taps(asig_beater *self, int taps)
{
    if (!self || !self->base.samples)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (taps < 1 || taps > 64)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->taps = taps;

    return ASIG_OK;
}

asig_status asig_beater_set_weights(asig_beater *self, int weight1, int weight2, int weight3)
{
    if (!self || !self->base.samples)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (weight1 > INT_MAX - 20 || weight2 > INT_MAX - 20 || weight3 > INT_MAX - 20)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->weight1 = weight1;
    self->weight2 = weight2;
    self->weight3 = weight3;

    return ASIG_OK;
}

asig_status asig_beater_new_pattern(asig_beater *self, int now)
{
    if (!self || !self->base.samples)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (now)
    {
        beater_make_table(self, 0);
        beater_make_sequence(self);
    }
    else
    {
        self->new_flag = 1;
    }

    return ASIG_OK;
}

asig_status asig_beater_fill(asig_beater *self)
{
    if (!self || !self->base.samples)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->fill_start = 1;

    return ASIG_OK;
}

asig_status asig_beater_store(asig_beater *self, int index)
{
    if (!self || !self->base.samples)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (index < 0 || index >= 32)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->preset[index][0] = self->taps;
    memcpy(self->preset[index] + 1, self->sequence, (size_t)self->taps * sizeof(int));

    return ASIG_OK;
}

asig_status asig_beater_recall(asig_beater *self, int index)
{
    if (!self || !self->base.samples)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (index < 0 || index >= 32 || self->preset[index][0] < 1 || self->preset[index][0] > 64)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->pre_call = index;
    if (!self->base.stream.active)
    {
        beater_make_preset_active(self, index);
    }

    return ASIG_OK;
}

asig_status asig_beater_set_presets(asig_beater *self, const int (*presets)[65], size_t count)
{
    if (!self || !self->base.samples)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (count > 32 || (count && !presets))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (size_t i = 0; i < count; i++)
    {
        if (presets[i][0] < 1 || presets[i][0] > 64)
        {
            return ASIG_INVALID_ARGUMENT;
        }
    }

    for (size_t i = 0; i < count; i++)
    {
        memcpy(self->preset[i], presets[i], (size_t)(presets[i][0] + 1) * sizeof(int));
    }

    return ASIG_OK;
}

asig_status asig_beater_init(
    asig_beater *self,
    double sample_rate,
    int frames,
    int poly,
    int taps,
    int weight1,
    int weight2,
    int weight3,
    uint32_t *random_state,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (poly <= 0 ||
        frames <= 0 ||
        poly > INT_MAX / frames ||
        (size_t)poly > SIZE_MAX / 5 ||
        !asig_multi_output_size_is_valid(frames, (size_t)poly * 5) ||
        taps < 1 ||
        taps > 64 ||
        weight1 > INT_MAX - 20 ||
        weight2 > INT_MAX - 20 ||
        weight3 > INT_MAX - 20)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_multi_output_init(
        &self->base,
        sample_rate,
        frames,
        (size_t)poly * 5,
        &selected,
        process_callback,
        self
    );
    if (status != ASIG_OK)
    {
        return status;
    }

    self->poly = poly;
    self->buffer_streams = self->base.samples + (size_t)0 * poly * frames;
    self->tap_buffer_streams = self->base.samples + (size_t)1 * poly * frames;
    self->amp_buffer_streams = self->base.samples + (size_t)2 * poly * frames;
    self->dur_buffer_streams = self->base.samples + (size_t)3 * poly * frames;
    self->end_buffer_streams = self->base.samples + (size_t)4 * poly * frames;
    self->time = 0.125;
    self->sample_to_sec = 1. / sample_rate;
    self->random_seed = 1;
    self->random_state = random_state ? random_state : &self->random_seed;
    self->taps = taps;
    self->weight1 = weight1;
    self->weight2 = weight2;
    self->weight3 = weight3;
    self->last_taps = self->last_weight1 = self->last_weight2 = self->last_weight3 = -1;
    self->pre_call = -1;
    self->current_time = -1.;
    self->tap_dur = .125;
    self->amplitudes = selected.alloc(selected.context, (size_t)poly * sizeof(asig_sample));
    if (!self->amplitudes)
    {
        asig_beater_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->amplitudes, 0, (size_t)poly * sizeof(asig_sample));
    beater_make_table(self, 0);
    beater_make_sequence(self);
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_beater_init_from_server(
    asig_beater *self,
    const asig_server *server,
    int poly,
    int taps,
    int weight1,
    int weight2,
    int weight3,
    uint32_t *random_state,
    const asig_allocator *allocator
)
{
    return asig_beater_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        poly,
        taps,
        weight1,
        weight2,
        weight3,
        random_state,
        allocator
    );
}

void asig_beater_restart(asig_beater *self)
{
    self->to_stop = 0;
    asig_beater_reset(self);
}
