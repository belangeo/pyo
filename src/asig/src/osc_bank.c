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

#include "osc_bank.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Bound signed lookup offsets and the required guard sample. */
static int table_is_valid(const asig_table *table)
{
    return table && table->data && table->size <= INT_MAX && asig_table_size_is_valid(table->size);
}

/* Preserve the ordinary integer wrap, falling back before any invalid cast or integer product. */
static asig_sample clip_position(asig_sample position, int size)
{
    if (!isfinite(position))
    {
        return 0;
    }

    if (position >= size)
    {
        asig_sample quotient = position / size;
        if ((double)quotient <= INT_MAX && (int)quotient <= INT_MAX / size)
        {
            position -= (int)quotient * size;
        }
        else
        {
            position = fmod((double)position, size);
        }
    }
    else if (position < 0)
    {
        asig_sample quotient = -position / size;
        if ((double)quotient < INT_MAX && (int)quotient + 1 <= INT_MAX / size)
        {
            position += ((int)quotient + 1) * size;
        }
        else
        {
            position = fmod((double)position, size);
            if (position < 0)
            {
                position += size;
            }
        }
    }

    if (position < 0 || (double)position >= size)
    {
        return 0;
    }

    return position;
}

static void set_frequencies(asig_osc_bank *self, asig_sample freq, asig_sample spread)
{
    int i;
    uint32_t seed;
    asig_sample rnd;
    asig_sample scl = freq * spread;

    if (self->fjit == 1)
    {
        seed = asig_random_next(self->random_state);

        for (i = 0; i < self->stages; i++)
        {
            seed = (seed * 15625 + 1) & 0xFFFF;
            rnd = seed * 1.52587890625e-07 - 0.005 + 1.0;
            self->frequencies[i] = (freq + scl * i) * rnd;
        }
    }
    else
    {
        for (i = 0; i < self->stages; i++)
        {
            self->frequencies[i] = freq + scl * i;
        }
    }
}

static void pick_frequency_targets(asig_osc_bank *self, asig_sample frndf, asig_sample frnda)
{
    int i;
    uint32_t seed;
    self->ftime -= 1.0;
    self->finc = frndf / self->base.sr * self->base.bufsize;

    if (frnda < 0)
    {
        frnda = 0.0;
    }
    else if (frnda > 1.0)
    {
        frnda = 1.0;
    }

    seed = asig_random_next(self->random_state);

    for (i = 0; i < self->stages; i++)
    {
        self->f_old_values[i] = self->f_values[i];
        seed = (seed * 15625 + 1) & 0xFFFF;
        self->f_values[i] = ((int)seed - 0x8000) * 3.0517578125e-05 * frnda * self->frequencies[i];
        self->f_diffs[i] = self->f_values[i] - self->f_old_values[i];
    }
}

static void pick_amplitude_targets(asig_osc_bank *self, asig_sample arndf, asig_sample arnda)
{
    int i;
    uint32_t seed;
    self->atime -= 1.0;
    self->ainc = arndf / self->base.sr * self->base.bufsize;

    if (arnda < 0)
    {
        arnda = 0.0;
    }
    else if (arnda > 1.0)
    {
        arnda = 1.0;
    }

    seed = asig_random_next(self->random_state);

    for (i = 0; i < self->stages; i++)
    {
        self->a_old_values[i] = self->a_values[i];
        seed = (seed * 15625 + 1) & 0xFFFF;
        self->a_values[i] = seed * 1.52587890625e-05 * arnda;
        self->a_diffs[i] = self->a_values[i] - self->a_old_values[i];
    }
}

static void generate(asig_osc_bank *self)
{
    asig_sample freq, spread, slope, frndf, frnda, arndf, arnda, amp, modamp, pos, inc, x, y, fpart;
    int i, j, ipart;
    const asig_sample *tablelist = self->table->data;
    int size = (int)self->table->size;
    asig_sample tabscl = size / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = 0.0;
    }

    freq = self->freq_stream ? self->freq_stream->data[0] : self->freq;
    spread = self->spread_stream ? self->spread_stream->data[0] : self->spread;
    slope = self->slope_stream ? self->slope_stream->data[0] : self->slope;
    frndf = self->frndf_stream ? self->frndf_stream->data[0] : self->frndf;
    frnda = self->frnda_stream ? self->frnda_stream->data[0] : self->frnda;
    arndf = self->arndf_stream ? self->arndf_stream->data[0] : self->arndf;
    arnda = self->arnda_stream ? self->arnda_stream->data[0] : self->arnda;

    if (freq != self->last_freq || spread != self->last_spread)
    {
        self->last_freq = freq;
        self->last_spread = spread;
        set_frequencies(self, freq, spread);
    }

    if (self->fjit != self->last_fjit)
    {
        self->last_fjit = self->fjit;
        set_frequencies(self, freq, spread);

        if (self->fjit == 0)
        {
            for (i = 0; i < self->stages; i++)
            {
                self->pointer_pos[i] = 0.0;
            }
        }
    }

    if (frnda == 0.0 && arnda == 0.0)
    {
        amp = self->amplitude;

        for (j = 0; j < self->stages; j++)
        {
            inc = self->frequencies[j] * tabscl;
            pos = self->pointer_pos[j];

            for (i = 0; i < self->base.bufsize; i++)
            {
                pos = clip_position(pos, size);
                ipart = (int)pos;
                fpart = pos - ipart;
                x = tablelist[ipart];
                y = tablelist[ipart + 1];
                self->base.data[i] += (x + (y - x) * fpart) * amp;
                pos += inc;
            }

            self->pointer_pos[j] = pos;
            amp *= slope;
        }
    }
    else if (frnda != 0.0 && arnda != 0.0)
    {
        if (self->ftime >= 1.0)
        {
            pick_frequency_targets(self, frndf, frnda);
        }

        if (self->atime >= 1.0)
        {
            pick_amplitude_targets(self, arndf, arnda);
        }

        amp = self->amplitude;

        for (j = 0; j < self->stages; j++)
        {
            inc = (self->frequencies[j] + (self->f_old_values[j] + self->f_diffs[j] * self->ftime)) * tabscl;
            pos = self->pointer_pos[j];
            modamp = (1.0 - arnda) + (self->a_old_values[j] + self->a_diffs[j] * self->atime);

            for (i = 0; i < self->base.bufsize; i++)
            {
                pos = clip_position(pos, size);
                ipart = (int)pos;
                fpart = pos - ipart;
                x = tablelist[ipart];
                y = tablelist[ipart + 1];
                self->base.data[i] += (x + (y - x) * fpart) * amp * modamp;
                pos += inc;
            }

            self->pointer_pos[j] = pos;
            amp *= slope;
        }

        self->ftime += self->finc;
        self->atime += self->ainc;
    }
    else if (frnda != 0.0 && arnda == 0.0)
    {
        if (self->ftime >= 1.0)
        {
            pick_frequency_targets(self, frndf, frnda);
        }

        amp = self->amplitude;

        for (j = 0; j < self->stages; j++)
        {
            inc = (self->frequencies[j] + (self->f_old_values[j] + self->f_diffs[j] * self->ftime)) * tabscl;
            pos = self->pointer_pos[j];

            for (i = 0; i < self->base.bufsize; i++)
            {
                pos = clip_position(pos, size);
                ipart = (int)pos;
                fpart = pos - ipart;
                x = tablelist[ipart];
                y = tablelist[ipart + 1];
                self->base.data[i] += (x + (y - x) * fpart) * amp;
                pos += inc;
            }

            self->pointer_pos[j] = pos;
            amp *= slope;
        }

        self->ftime += self->finc;
    }
    else if (frnda == 0.0 && arnda != 0.0)
    {
        if (self->atime >= 1.0)
        {
            pick_amplitude_targets(self, arndf, arnda);
        }

        amp = self->amplitude;

        for (j = 0; j < self->stages; j++)
        {
            inc = self->frequencies[j] * tabscl;
            pos = self->pointer_pos[j];
            modamp = (1.0 - arnda) + (self->a_old_values[j] + self->a_diffs[j] * self->atime);

            for (i = 0; i < self->base.bufsize; i++)
            {
                pos = clip_position(pos, size);
                ipart = (int)pos;
                fpart = pos - ipart;
                x = tablelist[ipart];
                y = tablelist[ipart + 1];
                self->base.data[i] += (x + (y - x) * fpart) * amp * modamp;
                pos += inc;
            }

            self->pointer_pos[j] = pos;
            amp *= slope;
        }

        self->atime += self->ainc;
    }
}

static void process_callback(void *object)
{
    asig_osc_bank_process(object);
}

asig_status asig_osc_bank_init(
    asig_osc_bank *self,
    double sample_rate,
    int frames,
    const asig_table *table,
    int stages,
    int fjit,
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
    if (!table_is_valid(table) || stages <= 0 || (size_t)stages > SIZE_MAX / (8 * sizeof(asig_sample)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    size_t bytes = (size_t)stages * 8 * sizeof(asig_sample);
    self->workspace = self->base.allocator.alloc(self->base.allocator.context, bytes);
    if (!self->workspace)
    {
        asig_osc_bank_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->workspace, 0, bytes);
    self->pointer_pos = self->workspace;
    self->frequencies = self->pointer_pos + stages;
    self->f_old_values = self->frequencies + stages;
    self->f_values = self->f_old_values + stages;
    self->f_diffs = self->f_values + stages;
    self->a_old_values = self->f_diffs + stages;
    self->a_values = self->a_old_values + stages;
    self->a_diffs = self->a_values + stages;
    self->table = table;
    self->stages = stages;
    self->fjit = fjit;
    self->last_freq = self->last_spread = -1;
    self->last_fjit = -1;
    self->ftime = self->atime = 1;
    self->amplitude = 1. / stages;
    self->random_state = random_state;
    self->freq = 100;
    self->spread = 1;
    self->slope = .9;
    self->frndf = 1;
    self->frnda = 0;
    self->arndf = 1;
    self->arnda = 0;

    return ASIG_OK;
}

asig_status asig_osc_bank_init_from_server(
    asig_osc_bank *self,
    const asig_server *server,
    const asig_table *table,
    int stages,
    int fjit,
    uint32_t *random_state,
    const asig_allocator *allocator
)
{
    return asig_osc_bank_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        table,
        stages,
        fjit,
        random_state,
        allocator
    );
}

void asig_osc_bank_process(asig_osc_bank *self)
{
    if (table_is_valid(self->table))
    {
        generate(self);
    }
    else
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
    }

    self->base.postprocess(&self->base);
}

void asig_osc_bank_destroy(asig_osc_bank *self)
{
    if (!self)
    {
        return;
    }

    if (self->workspace)
    {
        self->base.allocator.free(self->base.allocator.context, self->workspace);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_osc_bank_set_table(asig_osc_bank *self, const asig_table *table)
{
    if (!self || !self->base.data || !table_is_valid(table))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->table = table;

    return ASIG_OK;
}

asig_status asig_osc_bank_set_random_state(asig_osc_bank *self, uint32_t *random_state)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->random_state = random_state;

    return ASIG_OK;
}

asig_status asig_osc_bank_set_fjit(asig_osc_bank *self, int fjit)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->fjit = fjit;

    return ASIG_OK;
}

asig_status asig_osc_bank_set_freq(asig_osc_bank *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = value;
    self->freq_stream = source;

    return ASIG_OK;
}

asig_status asig_osc_bank_set_spread(asig_osc_bank *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->spread = value;
    self->spread_stream = source;

    return ASIG_OK;
}

asig_status asig_osc_bank_set_slope(asig_osc_bank *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->slope = value;
    self->slope_stream = source;

    return ASIG_OK;
}

asig_status asig_osc_bank_set_frndf(asig_osc_bank *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->frndf = value;
    self->frndf_stream = source;

    return ASIG_OK;
}

asig_status asig_osc_bank_set_frnda(asig_osc_bank *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->frnda = value;
    self->frnda_stream = source;

    return ASIG_OK;
}

asig_status asig_osc_bank_set_arndf(asig_osc_bank *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->arndf = value;
    self->arndf_stream = source;

    return ASIG_OK;
}

asig_status asig_osc_bank_set_arnda(asig_osc_bank *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->arnda = value;
    self->arnda_stream = source;

    return ASIG_OK;
}
