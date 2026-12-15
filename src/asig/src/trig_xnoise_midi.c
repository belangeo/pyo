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

#include "trig_xnoise_midi.h"
#include "trig_internal.h"

/* Draw from the explicitly connected or owned RNG word. */
static asig_sample uniform(asig_trig_xnoise_midi *self)
{

    return asig_random_uniform(self->random_state ? self->random_state : &self->seed);
}

/* Advance the connected or owned RNG word. */
static uint32_t next_random(asig_trig_xnoise_midi *self)
{

    return asig_random_next(self->random_state ? self->random_state : &self->seed);
}

static asig_sample kernel_convert(asig_trig_xnoise_midi *self)
{
    int midival;
    asig_sample val;

    midival = random_integer((self->value * (self->range_max - self->range_min)) + self->range_min);

    if (midival < 0)
    {
        midival = 0;
    }
    else if (midival > 127)
    {
        midival = 127;
    }

    if (self->scale == 0)
    {
        val = (asig_sample)midival;
    }
    else if (self->scale == 1)
    {
        val = 8.1757989156437 * RANDOM_POW(1.0594630943593, midival);
    }
    else if (self->scale == 2)
    {
        val = RANDOM_POW(1.0594630943593, midival - self->central_key);
    }
    else
    {
        val = midival;
    }

    return val;
}

static asig_sample kernel_uniform(asig_trig_xnoise_midi *self)
{

    return uniform(self);
}

static asig_sample kernel_linear_min(asig_trig_xnoise_midi *self)
{
    asig_sample a = uniform(self);
    asig_sample b = uniform(self);

    if (a < b)
    {
        return a;
    }
    else
    {
        return b;
    }
}

static asig_sample kernel_linear_max(asig_trig_xnoise_midi *self)
{
    asig_sample a = uniform(self);
    asig_sample b = uniform(self);

    if (a > b)
    {
        return a;
    }
    else
    {
        return b;
    }
}

static asig_sample kernel_triangle(asig_trig_xnoise_midi *self)
{
    asig_sample a = uniform(self);
    asig_sample b = uniform(self);

    return ((a + b) * 0.5);
}

/* MIDI exponential distributions use base-ten logarithms. */
static asig_sample kernel_expon_min(asig_trig_xnoise_midi *self)
{
    if (self->xx1 <= 0.0)
    {
        self->xx1 = 0.00001;
    }

    asig_sample val = -RANDOM_LOG10(uniform(self)) / self->xx1;

    if (val < 0.0)
    {
        return 0.0;
    }
    else if (val > 1.0)
    {
        return 1.0;
    }
    else
    {
        return val;
    }
}

static asig_sample kernel_expon_max(asig_trig_xnoise_midi *self)
{
    if (self->xx1 <= 0.0)
    {
        self->xx1 = 0.00001;
    }

    asig_sample val = 1.0 - (-RANDOM_LOG10(uniform(self)) / self->xx1);

    if (val < 0.0)
    {
        return 0.0;
    }
    else if (val > 1.0)
    {
        return 1.0;
    }
    else
    {
        return val;
    }
}

static asig_sample kernel_biexpon(asig_trig_xnoise_midi *self)
{
    asig_sample polar, val;

    if (self->xx1 <= 0.0)
    {
        self->xx1 = 0.00001;
    }

    asig_sample sum = uniform(self) * 2.0;

    if (sum > 1.0)
    {
        polar = -1;
        sum = 2.0 - sum;
    }
    else
    {
        polar = 1;
    }

    val = 0.5 * (polar * RANDOM_LOG10(sum) / self->xx1) + 0.5;

    if (val < 0.0)
    {
        return 0.0;
    }
    else if (val > 1.0)
    {
        return 1.0;
    }
    else
    {
        return val;
    }
}

static asig_sample kernel_cauchy(asig_trig_xnoise_midi *self)
{
    asig_sample rnd, val, dir;

    do
    {
        rnd = uniform(self);
    } while (rnd == 0.5);

    if (next_random(self) < (UINT32_MAX / 2))
    {
        dir = -1;
    }
    else
    {
        dir = 1;
    }

    val = 0.5 * (RANDOM_TAN(rnd) * self->xx1 *dir) + 0.5;

    if (val < 0.0)
    {
        return 0.0;
    }
    else if (val > 1.0)
    {
        return 1.0;
    }
    else
    {
        return val;
    }
}

static asig_sample kernel_weibull(asig_trig_xnoise_midi *self)
{
    asig_sample rnd, val;

    if (self->xx2 <= 0.0)
    {
        self->xx2 = 0.00001;
    }

    rnd = 1.0 / (1.0 - uniform(self));
    val = self->xx1 * RANDOM_POW(RANDOM_LOG(rnd), (1.0 / self->xx2));

    if (val < 0.0)
    {
        return 0.0;
    }
    else if (val > 1.0)
    {
        return 1.0;
    }
    else
    {
        return val;
    }
}

static asig_sample kernel_gaussian(asig_trig_xnoise_midi *self)
{
    asig_sample rnd, val;

    rnd = (uniform(self) + uniform(self) + uniform(self) + uniform(self) + uniform(self) + uniform(self));
    val = (self->xx2 * (rnd - 3.0) * 0.33 + self->xx1);

    if (val < 0.0)
    {
        return 0.0;
    }
    else if (val > 1.0)
    {
        return 1.0;
    }
    else
    {
        return val;
    }
}

static asig_sample kernel_poisson(asig_trig_xnoise_midi *self)
{
    int i, j, factorial;
    long tot;
    asig_sample val;

    if (self->xx1 < 0.1)
    {
        self->xx1 = 0.1;
    }

    if (self->xx2 < 0.1)
    {
        self->xx2 = 0.1;
    }

    if (self->xx1 != self->last_poisson_x1)
    {
        self->last_poisson_x1 = self->xx1;
        self->poisson_tab = 0;
        factorial = 1;

        for (i = 1; i < 12; i++)
        {
            factorial *= i;
            double mass = 1000.0 * (RANDOM_POW(2.7182818, -self->xx1) * RANDOM_POW(self->xx1, i) / factorial);
            tot = !isfinite(mass) || mass < 0 ? 0 : mass > 2000-self->poisson_tab ? 2000-self->poisson_tab : (long)mass;

            for (j = 0; j < tot; j++)
            {
                self->poisson_buffer[self->poisson_tab] = i;
                self->poisson_tab++;
            }
        }
    }

    if (self->poisson_tab == 0)
    {
        self->poisson_buffer[0] = 0;
        self->poisson_tab = 1;
    }

    val = self->poisson_buffer[next_random(self) % self->poisson_tab] / 12.0 * self->xx2;

    if (val < 0.0)
    {
        return 0.0;
    }
    else if (val > 1.0)
    {
        return 1.0;
    }
    else
    {
        return val;
    }
}

static asig_sample kernel_walker(asig_trig_xnoise_midi *self)
{
    unsigned int modulo, dir;

    if (self->xx2 < 0.002)
    {
        self->xx2 = 0.002;
    }

    modulo = random_walker_modulo(self->xx2 * 1000.0);
    dir = next_random(self) % 100;

    if (dir < 50)
    {
        self->walker_value += ((asig_sample)(next_random(self) % modulo) * 0.001);
    }
    else
    {
        self->walker_value -= ((asig_sample)(next_random(self) % modulo) * 0.001);
    }

    if (self->walker_value > self->xx1)
    {
        self->walker_value = self->xx1;
    }
    else if (self->walker_value < 0.0)
    {
        self->walker_value = 0.0;
    }

    return self->walker_value;
}

static asig_sample kernel_loopseg(asig_trig_xnoise_midi *self)
{
    unsigned int modulo, dir;

    if (self->loop_choice == 0)
    {

        self->loop_count_play = self->loop_time = 0;

        if (self->xx2 < 0.002)
        {
            self->xx2 = 0.002;
        }

        modulo = random_walker_modulo(self->xx2 * 1000.0);
        dir = next_random(self) % 100;

        if (dir < 50)
        {
            self->walker_value += ((asig_sample)(next_random(self) % modulo) * 0.001);
        }
        else
        {
            self->walker_value -= ((asig_sample)(next_random(self) % modulo) * 0.001);
        }

        if (self->walker_value > self->xx1)
        {
            self->walker_value = self->xx1;
        }
        else if (self->walker_value < 0.0)
        {
            self->walker_value = 0.0;
        }

        self->loop_buffer[self->loop_count_rec++] = self->walker_value;

        if (self->loop_count_rec < self->loop_len)
        {
            self->loop_choice = 0;
        }
        else
        {
            self->loop_choice = 1;
            self->loop_stop = (next_random(self) % 4) + 1;
        }
    }
    else
    {
        self->loop_count_rec = 0;

        self->walker_value = self->loop_buffer[self->loop_count_play++];

        if (self->loop_count_play < self->loop_len)
        {
            self->loop_choice = 1;
        }
        else
        {
            self->loop_count_play = 0;
            self->loop_time++;
        }

        if (self->loop_time == self->loop_stop)
        {
            self->loop_choice = 0;
            self->loop_len = (next_random(self) % 10) + 3;
        }
    }

    return self->walker_value;
}

static void select_type(asig_trig_xnoise_midi *self)
{

    switch (self->type)
    {
        case 0:
            self->type_func_ptr = kernel_uniform;
            break;

        case 1:
            self->type_func_ptr = kernel_linear_min;
            break;

        case 2:
            self->type_func_ptr = kernel_linear_max;
            break;

        case 3:
            self->type_func_ptr = kernel_triangle;
            break;

        case 4:
            self->type_func_ptr = kernel_expon_min;
            break;

        case 5:
            self->type_func_ptr = kernel_expon_max;
            break;

        case 6:
            self->type_func_ptr = kernel_biexpon;
            break;

        case 7:
            self->type_func_ptr = kernel_cauchy;
            break;

        case 8:
            self->type_func_ptr = kernel_weibull;
            break;

        case 9:
            self->type_func_ptr = kernel_gaussian;
            break;

        case 10:
            self->type_func_ptr = kernel_poisson;
            break;

        case 11:
            self->type_func_ptr = kernel_walker;
            break;

        case 12:
            self->type_func_ptr = kernel_loopseg;
            break;
    }
}

void asig_trig_xnoise_midi_reset_random(asig_trig_xnoise_midi *self)
{
    self->value = 0;
    self->xx1 = self->xx2 = self->walker_value = .5;
    self->last_poisson_x1 = -99;
    self->poisson_tab = 0;
    memset(self->poisson_buffer,0,sizeof(self->poisson_buffer));
    memset(self->loop_buffer,0,sizeof(self->loop_buffer));
    self->loop_choice = self->loop_count_play = self->loop_time = self->loop_count_rec = self->loop_stop = 0;
    self->loop_len = (next_random(self)%10)+3;
}

static void kernel_generate_ii(asig_trig_xnoise_midi *self)
{
    int i;
    const asig_sample *in = self->input_stream->data;
    self->xx1 = self->x1;
    self->xx2 = self->x2;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (in[i] == 1)
        {
            self->value = (*self->type_func_ptr)(self);
            self->value = kernel_convert(self);
        }

        self->base.data[i] = self->value;
    }
}

static void kernel_generate_ai(asig_trig_xnoise_midi *self)
{
    int i;
    const asig_sample *in = self->input_stream->data;
    const asig_sample *x1 = self->x1_stream->data;
    self->xx2 = self->x2;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (in[i] == 1)
        {
            self->xx1 = x1[i];
            self->value = (*self->type_func_ptr)(self);
            self->value = kernel_convert(self);
        }

        self->base.data[i] = self->value;
    }
}

static void kernel_generate_ia(asig_trig_xnoise_midi *self)
{
    int i;
    const asig_sample *in = self->input_stream->data;
    self->xx1 = self->x1;
    const asig_sample *x2 = self->x2_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (in[i] == 1)
        {
            self->xx2 = x2[i];
            self->value = (*self->type_func_ptr)(self);
            self->value = kernel_convert(self);
        }

        self->base.data[i] = self->value;
    }
}

static void kernel_generate_aa(asig_trig_xnoise_midi *self)
{
    int i;
    const asig_sample *in = self->input_stream->data;
    const asig_sample *x1 = self->x1_stream->data;
    const asig_sample *x2 = self->x2_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (in[i] == 1)
        {
            self->xx1 = x1[i];
            self->xx2 = x2[i];
            self->value = (*self->type_func_ptr)(self);
            self->value = kernel_convert(self);
        }

        self->base.data[i] = self->value;
    }
}

/* Cache scalar/audio mode selection independently of output arithmetic. */
static void select_process(asig_trig_xnoise_midi *self)
{
    if (self->x1_stream == NULL && self->x2_stream == NULL)
    {
        self->process = kernel_generate_ii;
    }
    else if (self->x1_stream != NULL && self->x2_stream == NULL)
    {
        self->process = kernel_generate_ai;
    }
    else if (self->x1_stream == NULL && self->x2_stream != NULL)
    {
        self->process = kernel_generate_ia;
    }
    else if (self->x1_stream != NULL && self->x2_stream != NULL)
    {
        self->process = kernel_generate_aa;
    }
}

/* Native stream callbacks carry the concrete object as an opaque owner. */
static void process_callback(void *object)
{
    asig_trig_xnoise_midi_process(object);
}

asig_status asig_trig_xnoise_midi_init(
    asig_trig_xnoise_midi *self,
    double sample_rate,
    int frames,
    const asig_allocator *allocator
)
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

    self->x1 = 0.5;
    self->x2 = 0.5;
    self->range_max = 127;
    self->central_key = 64;
    self->seed = 1;
    select_type(self);
    asig_trig_xnoise_midi_reset_random(self);
    select_process(self);

    return ASIG_OK;
}

asig_status asig_trig_xnoise_midi_init_from_server(
    asig_trig_xnoise_midi *self,
    const asig_server *server,
    const asig_allocator *allocator
)
{
    return asig_trig_xnoise_midi_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_trig_xnoise_midi_process(asig_trig_xnoise_midi *self)
{
    if (!self->input_stream)
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
        return;
    }

    self->process(self);
    self->base.postprocess(&self->base);
}

void asig_trig_xnoise_midi_destroy(asig_trig_xnoise_midi *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_trig_xnoise_midi_set_input(asig_trig_xnoise_midi *self, double value, const asig_stream *source)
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

asig_status asig_trig_xnoise_midi_set_x1(asig_trig_xnoise_midi *self, double value, const asig_stream *source)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value) || (source && !asig_stream_is_valid(
        source,
        self->base.bufsize
    )))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->x1 = value;
    self->x1_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_trig_xnoise_midi_set_x2(asig_trig_xnoise_midi *self, double value, const asig_stream *source)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value) || (source && !asig_stream_is_valid(
        source,
        self->base.bufsize
    )))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->x2 = value;
    self->x2_stream = source;
    select_process(self);

    return ASIG_OK;
}

void asig_trig_xnoise_midi_set_random_state(asig_trig_xnoise_midi *self, uint32_t *state)
{
    self->random_state = state;
}

asig_status asig_trig_xnoise_midi_set_type(asig_trig_xnoise_midi *self, int type)
{
    if (!self || type < 0 || type > 12)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->type = type;
    select_type(self);

    return ASIG_OK;
}

asig_status asig_trig_xnoise_midi_set_mapping(asig_trig_xnoise_midi *self, int scale, int minimum, int maximum)
{
    int64_t sum = (int64_t)minimum + maximum;
    int64_t difference = (int64_t)maximum - minimum;
    if (!self || scale < 0 || scale > 2 || sum < INT_MIN || sum > INT_MAX ||
        difference < INT_MIN || difference > INT_MAX)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->scale = scale;
    self->range_min = minimum;
    self->range_max = maximum;
    self->central_key = (int)(sum / 2);

    return ASIG_OK;
}
