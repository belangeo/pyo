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

#include "ir_pulse.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Precision-selected sin operation. */
#ifdef ASIG_USE_DOUBLE
#define FIR_SIN sin
#else
#define FIR_SIN sinf
#endif // ASIG_USE_DOUBLE

/* Precision-selected cos operation. */
#ifdef ASIG_USE_DOUBLE
#define FIR_COS cos
#else
#define FIR_COS cosf
#endif // ASIG_USE_DOUBLE

/* Precision-selected fabs operation. */
#ifdef ASIG_USE_DOUBLE
#define FIR_FABS fabs
#else
#define FIR_FABS fabsf
#endif // ASIG_USE_DOUBLE

static void ir_pulse_create_impulse(asig_ir_pulse *self, asig_sample freq, asig_sample bandwidth)
{
    int i, n, w, bw, dir, gate;
    asig_sample val, sum;

    sum = 0.0;

    if (freq < 1)
    {
        freq = 1.0;
    }
    else if (freq > (self->base.sr * 0.5))
    {
        freq = self->base.sr * 0.5;
    }

    if (bandwidth < 1)
    {
        bandwidth = 1.0;
    }
    else if (bandwidth > (self->base.sr * 0.5))
    {
        bandwidth = self->base.sr * 0.5;
    }

    switch (self->filter_type)
    {
        case 0:
            /* PULSE */
            w = (int)(self->base.sr / freq);
            bw = (int)(self->base.sr / bandwidth);

            for (i = 0; i < self->size; i++)
            {
                if ((i % w) <= bw)
                {
                    val = 1.0;
                    self->impulse[i] = val;
                    sum += val;
                }
                else
                {
                    self->impulse[i] = 0.0;
                }

            }

            for (i = 0; i < self->size; i++)
            {
                self->impulse[i] /= sum;
            }

            break;

        case 1:
            /* PULSELP */
            w = (int)(self->base.sr / freq);
            bw = (int)(self->base.sr / bandwidth);

            for (i = 0; i < self->size; i++)
            {
                if ((i % w) <= bw)
                {
                    n = i % w;
                    val = 0.5 * (1.0 - FIR_COS(6.283185307179586476925286766559 * n / (bw - 1)));
                    self->impulse[i] = val;
                    sum += val;
                }
                else
                {
                    self->impulse[i] = 0.0;
                }

            }

            for (i = 0; i < self->size; i++)
            {
                self->impulse[i] /= sum;
            }

            break;

        case 2:
            /* PULSEODD */
            w = (int)(self->base.sr / (freq * 2));
            bw = (int)(self->base.sr / bandwidth);
            dir = 0;
            gate = 0;

            for (i = 0; i < self->size; i++)
            {
                if ((i % w) <= bw)
                {
                    if (gate == 1)
                    {
                        dir++;
                        gate = 0;
                    }

                    if ((dir % 2) == 0)
                    {
                        val = 1.0;
                    }
                    else
                    {
                        val = -1.0;
                    }

                    self->impulse[i] = val;
                    sum += FIR_FABS(val);
                }
                else
                {
                    gate = 1;
                    self->impulse[i] = 0.0;
                }
            }

            for (i = 0; i < self->size; i++)
            {
                self->impulse[i] /= sum;
            }

            break;

        case 3:
            /* PULSEODDLP */
            w = (int)(self->base.sr / (freq * 2));
            bw = (int)(self->base.sr / bandwidth);
            dir = 0;
            gate = 0;

            for (i = 0; i < self->size; i++)
            {
                if ((i % w) <= bw)
                {
                    n = i % w;
                    val = 0.5 * (1.0 - FIR_COS(6.283185307179586476925286766559 * n / (bw - 1)));

                    if (gate == 1)
                    {
                        dir++;
                        gate = 0;
                    }

                    if ((dir % 2) == 1)
                    {
                        val = -val;
                    }

                    self->impulse[i] = val;
                    sum += FIR_FABS(val);
                }
                else
                {
                    gate = 1;
                    self->impulse[i] = 0.0;
                }
            }

            for (i = 0; i < self->size; i++)
            {
                self->impulse[i] /= sum;
            }

            break;
    }
}


static void ir_pulse_filters(asig_ir_pulse *self)
{
    int i, j, tmp_count;
    asig_sample freq, bw;

    const asig_sample *in = self->input->data;

    if (self->freq_stream == NULL)
    {
        freq = self->freq;
    }
    else
    {
        asig_sample *fr = self->freq_stream->data;
        freq = fr[0];
    }

    if (self->bandwidth_stream == NULL)
    {
        bw = self->bandwidth;
    }
    else
    {
        asig_sample *band = self->bandwidth_stream->data;
        bw = band[0];
    }

    asig_sample checked_freq = freq;
    asig_sample checked_bw = bw;
    if (checked_freq < 1)
    {
        checked_freq = 1;
    }
    else if (checked_freq > self->base.sr * .5)
    {
        checked_freq = self->base.sr * .5;
    }

    if (checked_bw < 1)
    {
        checked_bw = 1;
    }
    else if (checked_bw > self->base.sr * .5)
    {
        checked_bw = self->base.sr * .5;
    }

    double period = self->base.sr / (self->filter_type >= 2 ? checked_freq * 2 : checked_freq);
    double width = self->base.sr / checked_bw;
    if (self->filter_type >= 0 && self->filter_type <= 3 &&
        (!isfinite(period) || !isfinite(width) || period < 1 || width < 1 ||
         period >= (double)INT_MAX + 1 || width >= (double)INT_MAX + 1))
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));

        return;
    }

    if (freq != self->last_freq || bw != self->last_bandwidth || self->changed == 1)
    {
        ir_pulse_create_impulse(self, freq, bw);
        self->last_freq = freq;
        self->last_bandwidth = bw;
        self->changed = 0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = 0.0;
        tmp_count = self->count;

        for (j = 0; j < self->size; j++)
        {
            if (tmp_count < 0)
            {
                tmp_count += self->size;
            }

            self->base.data[i] += self->input_tmp[tmp_count--] * self->impulse[j];
        }

        self->count++;

        if (self->count == self->size)
        {
            self->count = 0;
        }

        self->input_tmp[self->count] = in[i];
    }
}

static void process_callback(void *object)
{
    asig_ir_pulse_process(object);
}

asig_status asig_ir_pulse_init(
    asig_ir_pulse *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int order,
    int filter_type,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (order <= 0 || order >= INT_MAX - 1)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    order += order % 2;
    int size = order + 1;
    if ((size_t)size > SIZE_MAX / sizeof(asig_sample))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (!asig_stream_is_valid(input, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input = input;
    self->size = size;
    self->order = order;
    self->input_tmp = selected.alloc(selected.context, (size_t)size * sizeof(asig_sample));
    if (!self->input_tmp)
    {
        asig_ir_pulse_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->input_tmp, 0, (size_t)size * sizeof(asig_sample));
    self->impulse = selected.alloc(selected.context, (size_t)size * sizeof(asig_sample));
    if (!self->impulse)
    {
        asig_ir_pulse_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->impulse, 0, (size_t)size * sizeof(asig_sample));
    self->filter_type = filter_type;
    self->freq = 500;
    self->last_freq = -1;
    self->bandwidth = 2500;
    self->last_bandwidth = -1;

    return ASIG_OK;
}

asig_status asig_ir_pulse_init_from_server(
    asig_ir_pulse *self,
    const asig_server *server,
    const asig_stream *input,
    int order,
    int filter_type,
    const asig_allocator *allocator
)
{
    return asig_ir_pulse_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        order,
        filter_type,
        allocator
    );
}

void asig_ir_pulse_destroy(asig_ir_pulse *self)
{
    if (!self)
    {
        return;
    }

    if (self->input_tmp)
    {
        self->base.allocator.free(self->base.allocator.context, self->input_tmp);
    }

    if (self->impulse)
    {
        self->base.allocator.free(self->base.allocator.context, self->impulse);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_ir_pulse_set_input(asig_ir_pulse *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize) || input->data == self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_ir_pulse_set_freq(asig_ir_pulse *self, double value)
{
    if (!self || !self->base.data || isnan(value))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = value;
    self->freq_stream = NULL;

    return ASIG_OK;
}

asig_status asig_ir_pulse_set_freq_stream(asig_ir_pulse *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq_stream = source;

    return ASIG_OK;
}

asig_status asig_ir_pulse_set_bandwidth(asig_ir_pulse *self, double value)
{
    if (!self || !self->base.data || isnan(value))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->bandwidth = value;
    self->bandwidth_stream = NULL;

    return ASIG_OK;
}

asig_status asig_ir_pulse_set_bandwidth_stream(asig_ir_pulse *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->bandwidth_stream = source;

    return ASIG_OK;
}

asig_status asig_ir_pulse_set_type(asig_ir_pulse *self, int value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->filter_type = value;
    self->changed = 1;

    return ASIG_OK;
}

void asig_ir_pulse_process(asig_ir_pulse *self)
{
    ir_pulse_filters(self);
    self->base.postprocess(&self->base);
}
