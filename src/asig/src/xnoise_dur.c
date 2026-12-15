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

#include "xnoise_dur.h"
#include "random_internal.h"

/* Draw a uniform value from the connected or owned RNG word. */
static asig_sample uniform(asig_xnoise_dur *self)
{

    return asig_random_uniform(self->random_state ? self->random_state : &self->seed);
}

/* Advance the connected or owned RNG word. */
static uint32_t next_random(asig_xnoise_dur *self)
{

    return asig_random_next(self->random_state ? self->random_state : &self->seed);
}

static asig_sample kernel_uniform(asig_xnoise_dur *self)
{

    return uniform(self);
}

static asig_sample kernel_linear_min(asig_xnoise_dur *self)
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

static asig_sample kernel_linear_max(asig_xnoise_dur *self)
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

static asig_sample kernel_triangle(asig_xnoise_dur *self)
{
    asig_sample a = uniform(self);
    asig_sample b = uniform(self);

    return ((a + b) * 0.5);
}

static asig_sample kernel_expon_min(asig_xnoise_dur *self)
{
    if (self->xx1 <= 0.0)
    {
        self->xx1 = 0.00001;
    }

    asig_sample val = -RANDOM_LOG(uniform(self)) / self->xx1;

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

static asig_sample kernel_expon_max(asig_xnoise_dur *self)
{
    if (self->xx1 <= 0.0)
    {
        self->xx1 = 0.00001;
    }

    asig_sample val = 1.0 - (-RANDOM_LOG(uniform(self)) / self->xx1);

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

static asig_sample kernel_biexpon(asig_xnoise_dur *self)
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

    val = 0.5 * (polar * RANDOM_LOG(sum) / self->xx1) + 0.5;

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

static asig_sample kernel_cauchy(asig_xnoise_dur *self)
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

    val = 0.5 * (RANDOM_TAN(rnd) * self->xx1 * dir) + 0.5;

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

static asig_sample kernel_weibull(asig_xnoise_dur *self)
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

static asig_sample kernel_gaussian(asig_xnoise_dur *self)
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

static asig_sample kernel_poisson(asig_xnoise_dur *self)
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

static asig_sample kernel_walker(asig_xnoise_dur *self)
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

static asig_sample kernel_loopseg(asig_xnoise_dur *self)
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

static void kernel_generate(asig_xnoise_dur *self)
{
    int i;
    asig_sample min, max;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->time += self->inc;

        if (self->time < 0.0)
        {
            self->time += 1.0;
        }
        else if (self->time >= 1.0)
        {
            self->time -= 1.0;

            if (self->x1_stream == NULL)
            {
                self->xx1 = self->x1;
            }
            else
            {
                self->xx1 = self->x1_stream->data[i];
            }

            if (self->x2_stream == NULL)
            {
                self->xx2 = self->x2;
            }
            else
            {
                self->xx2 = self->x2_stream->data[i];
            }

            if (self->min_stream == NULL)
            {
                min = self->min;
            }
            else
            {
                min = self->min_stream->data[i];
            }

            if (self->max_stream == NULL)
            {
                max = self->max;
            }
            else
            {
                max = self->max_stream->data[i];
            }

            if (min > max)
            {
                max = min;
            }

            self->value = (*self->type_func_ptr)(self) * (max - min) + min;

            if (self->value == 0.0)
            {
                self->inc = 0.0;
            }
            else
            {
                self->inc = (1.0 / self->value) / self->base.sr;
            }
        }

        self->base.data[i] = self->value;
    }
}

static void select_type(asig_xnoise_dur *self)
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

static void select_process(asig_xnoise_dur *self)
{
    

    self->process = kernel_generate;

}

static void process_callback(void *object)
{
    asig_xnoise_dur_process(object);
}

asig_status asig_xnoise_dur_init(
    asig_xnoise_dur *self,
    double sample_rate,
    int frames,
    uint32_t *random_state,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self,0,sizeof(*self));
    asig_status status = asig_object_init(&self->base,sample_rate,frames,&selected,process_callback,self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->x1 = 0.5;
    self->x2 = 0.5;
    self->min = 0;
    self->max = 1;
    self->seed = 1;
    self->random_state = random_state;
    select_type(self);
    select_process(self);
    asig_xnoise_dur_reset(self);

    return ASIG_OK;
}

asig_status asig_xnoise_dur_init_from_server(
    asig_xnoise_dur *self,
    const asig_server *server,
    uint32_t *random_state,
    const asig_allocator *allocator
)
{
    return asig_xnoise_dur_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        random_state,
        allocator
    );
}

void asig_xnoise_dur_process(asig_xnoise_dur *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_xnoise_dur_set_x1(asig_xnoise_dur *self, double value, const asig_stream *source)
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

asig_status asig_xnoise_dur_set_x2(asig_xnoise_dur *self, double value, const asig_stream *source)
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

asig_status asig_xnoise_dur_set_min(asig_xnoise_dur *self, double value, const asig_stream *source)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value) || (source && !asig_stream_is_valid(
        source,
        self->base.bufsize
    )))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->min = value;
    self->min_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_xnoise_dur_set_max(asig_xnoise_dur *self, double value, const asig_stream *source)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value) || (source && !asig_stream_is_valid(
        source,
        self->base.bufsize
    )))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->max = value;
    self->max_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_xnoise_dur_set_random_state(asig_xnoise_dur *self, uint32_t *state)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->random_state = state;

    return ASIG_OK;
}

asig_status asig_xnoise_dur_set_type(asig_xnoise_dur *self, int type)
{
    if (!self || type < 0 || type > 12)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->type = type;
    select_type(self);

    return ASIG_OK;
}

void asig_xnoise_dur_reset(asig_xnoise_dur *self)
{
    asig_sample minimum = self->min_stream ? self->min_stream->data[0] : (asig_sample)self->min;
    asig_sample maximum = self->max_stream ? self->max_stream->data[0] : (asig_sample)self->max;
    self->value = (minimum+maximum)*.5;
    self->inc = self->value == 0 ? 0 : (1.0/self->value)/self->base.sr;
    self->time = 1;
    self->xx1 = self->xx2 = self->walker_value = .5;
    self->last_poisson_x1 = -99;
    self->poisson_tab = 0;
    memset(self->poisson_buffer,0,sizeof(self->poisson_buffer));
    memset(self->loop_buffer,0,sizeof(self->loop_buffer));
    self->loop_choice = self->loop_count_play = self->loop_time = self->loop_count_rec = self->loop_stop = 0;
    self->loop_len = (next_random(self)%10)+3;
}

void asig_xnoise_dur_destroy(asig_xnoise_dur *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self,0,sizeof(*self));
}
