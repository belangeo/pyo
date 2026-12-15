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

#include "particle.h"
#include "granular_internal.h"

#include <math.h>
#include <string.h>

/* Sample-precision numerical operations. */
#ifdef ASIG_USE_DOUBLE
#define GRAIN_SQRT sqrt
#else
#define GRAIN_SQRT sqrtf
#endif // ASIG_USE_DOUBLE

/* Fixed maximum number of concurrent grain slots. */
#define MAX_GRAINS 4096

/* Active grains select direct reads only while their complete resource ranges are valid. */
enum
{
    PARTICLE_GRAIN_VALIDATED = 1,
    PARTICLE_GRAIN_GUARDED = 2
};

/* Recheck retained grain state against live table dimensions before using direct reads. */
static int particle_grain_mode(
    const asig_table *table,
    const asig_table *env,
    asig_sample phase,
    asig_sample position,
    asig_sample length,
    asig_sample increment
)
{
    if (table->data && env->data && table->size > 0 && env->size > 0 &&
        table->size <= INT_MAX / 4 && env->size <= INT_MAX / 4 &&
        phase >= 0 && phase < 1 && position >= 0 && length >= 0 &&
        position + length < table->size && increment >= 0 && isfinite(increment))
    {
        return PARTICLE_GRAIN_VALIDATED;
    }

    return PARTICLE_GRAIN_GUARDED;
}

/* Check a linear interpolation pair together, retaining guarded fallback behavior. */
static inline asig_sample particle_read(const asig_sample *data, ptrdiff_t size, asig_sample position)
{
    if (data && position >= 0 && position < size)
    {
        ptrdiff_t index = (ptrdiff_t)position;
        asig_sample first = data[index];

        return first + (data[index + 1] - first) * (position - index);
    }

    ptrdiff_t index = granular_index(position);
    asig_sample first = granular_sample(data, (size_t)size, index);
    asig_sample second = granular_sample(data, (size_t)size, index + 1);

    return first + (second - first) * (position - index);
}

/* Validated grains have finite nonnegative coordinates; retain the rounded endpoint fallback. */
static inline asig_sample particle_read_validated(const asig_sample *data, ptrdiff_t size, asig_sample position)
{
    ptrdiff_t index = (ptrdiff_t)position;

    if (index >= size)
    {
        return particle_read(data, size, position);
    }

    asig_sample first = data[index];

    return first + (data[index + 1] - first) * (position - index);
}

static void particle_transform_mono_i(asig_particle *self)
{
    /* The allocator gives each grain plane a disjoint range. */
    asig_sample *restrict grain_gpos = self->gpos;
    asig_sample *restrict grain_glen = self->glen;
    asig_sample *restrict grain_inc = self->inc;
    asig_sample *restrict grain_phase = self->phase;
    int *restrict grain_flags = self->flags;

    asig_sample dens, inc, index, amp, phase, val;
    int i, j, flag = 0;
    asig_sample pit = 0, pos = 0, dur = 0, dev = 0;

    const asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;

    const asig_sample *envlist = self->env->data;
    ptrdiff_t envsize = self->env->size;

    dens = self->dens;

    if (dens < 0.0)
    {
        dens = 0.0;
    }

    inc = dens * self->one_on_sr * self->dev_factor;

    for (i = 0; i < self->base.bufsize * (int)self->base.output_count; i++)
    {
        self->base.samples[i] = 0.0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->timer += inc;

        if (self->timer >= 1.0)
        {
            self->timer -= 1.0;
            flag = 1;
        }

        /* need to start a new grain */
        if (flag)
        {
            for (j = 0; j < MAX_GRAINS; j++)
            {
                if (grain_flags[j] == 0)
                {
                    grain_flags[j] = 1;

                    if (j >= self->num)
                    {
                        self->num = j + 1;
                    }

                    if ((self->pitch_stream != NULL) == 0)
                    {
                        pit = self->pitch;
                    }
                    else
                    {
                        pit = self->pitch_stream->data[i];
                    }

                    if ((self->pos_stream != NULL) == 0)
                    {
                        pos = self->pos;
                    }
                    else
                    {
                        pos = self->pos_stream->data[i];
                    }

                    if ((self->dur_stream != NULL) == 0)
                    {
                        dur = self->dur;
                    }
                    else
                    {
                        dur = self->dur_stream->data[i];
                    }

                    if ((self->dev_stream != NULL) == 0)
                    {
                        dev = self->dev;
                    }
                    else
                    {
                        dev = self->dev_stream->data[i];
                    }

                    if (pit < 0.0)
                    {
                        pit = -pit;
                    }

                    if (pos < 0.0)
                    {
                        pos = 0.0;
                    }
                    else if (pos >= size)
                    {
                        pos = (asig_sample)size;
                    }

                    if (dur < 0.0001)
                    {
                        dur = 0.0001;
                    }

                    if (dev < 0.0)
                    {
                        dev = 0.0;
                    }
                    else if (dev > 1.0)
                    {
                        dev = 1.0;
                    }

                    grain_gpos[j] = pos;
                    grain_glen[j] = dur * self->base.sr * pit * self->sr_scale;

                    if ((pos + grain_glen[j]) >= size || (pos + grain_glen[j]) < 0)
                    {
                        grain_flags[j] = 0;
                    }

                    grain_phase[j] = 0.0;
                    grain_inc[j] = 1.0 / (dur * self->base.sr);
                    self->dev_factor = (asig_random_uniform(self->random_state) * 2.0 - 1.0) * dev + 1.0;

                    if (grain_flags[j])
                    {
                        grain_flags[j] = particle_grain_mode(
                            self->table,
                            self->env,
                            grain_phase[j],
                            grain_gpos[j],
                            grain_glen[j],
                            grain_inc[j]
                        );
                    }

                    break;
                }
            }
        }

        /* compute active grains */
        for (j = 0; j < self->num; j++)
        {
            if (grain_flags[j])
            {
                phase = grain_phase[j];
                /* compute envelope */
                index = phase * envsize;
                asig_sample source_index = phase * grain_glen[j] + grain_gpos[j];

                if (grain_flags[j] == PARTICLE_GRAIN_VALIDATED)
                {
                    amp = particle_read_validated(envlist, envsize, index);
                    val = particle_read_validated(tablelist, size, source_index) * amp;
                }
                else
                {
                    amp = particle_read(envlist, envsize, index);
                    val = particle_read(tablelist, size, source_index) * amp;
                }

                self->base.samples[i] += val;
                phase += grain_inc[j];

                if (phase >= 1.0)
                {
                    grain_flags[j] = 0;
                }
                else
                {
                    grain_phase[j] = phase;
                }

            }
        }

        flag = 0;
    }
}

static void particle_transform_mono_a(asig_particle *self)
{
    /* The allocator gives each grain plane a disjoint range. */
    asig_sample *restrict grain_gpos = self->gpos;
    asig_sample *restrict grain_glen = self->glen;
    asig_sample *restrict grain_inc = self->inc;
    asig_sample *restrict grain_phase = self->phase;
    int *restrict grain_flags = self->flags;

    asig_sample dens, index, amp, phase, val;
    int i, j, flag = 0;
    asig_sample pit = 0, pos = 0, dur = 0, dev = 0;

    const asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;

    const asig_sample *envlist = self->env->data;
    ptrdiff_t envsize = self->env->size;

    const asig_sample *density = self->dens_stream->data;

    for (i = 0; i < self->base.bufsize * (int)self->base.output_count; i++)
    {
        self->base.samples[i] = 0.0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (density[i] < 0.0)
        {
            dens = 0.0;
        }
        else
        {
            dens = density[i];
        }

        self->timer += dens * self->one_on_sr * self->dev_factor;

        if (self->timer >= 1.0)
        {
            self->timer -= 1.0;
            flag = 1;
        }

        /* need to start a new grain */
        if (flag)
        {
            for (j = 0; j < MAX_GRAINS; j++)
            {
                if (grain_flags[j] == 0)
                {
                    grain_flags[j] = 1;

                    if (j >= self->num)
                    {
                        self->num = j + 1;
                    }

                    if ((self->pitch_stream != NULL) == 0)
                    {
                        pit = self->pitch;
                    }
                    else
                    {
                        pit = self->pitch_stream->data[i];
                    }

                    if ((self->pos_stream != NULL) == 0)
                    {
                        pos = self->pos;
                    }
                    else
                    {
                        pos = self->pos_stream->data[i];
                    }

                    if ((self->dur_stream != NULL) == 0)
                    {
                        dur = self->dur;
                    }
                    else
                    {
                        dur = self->dur_stream->data[i];
                    }

                    if ((self->dev_stream != NULL) == 0)
                    {
                        dev = self->dev;
                    }
                    else
                    {
                        dev = self->dev_stream->data[i];
                    }

                    if (pit < 0.0)
                    {
                        pit = -pit;
                    }

                    if (pos < 0.0)
                    {
                        pos = 0.0;
                    }
                    else if (pos >= size)
                    {
                        pos = (asig_sample)size;
                    }

                    if (dur < 0.0001)
                    {
                        dur = 0.0001;
                    }

                    if (dev < 0.0)
                    {
                        dev = 0.0;
                    }
                    else if (dev > 1.0)
                    {
                        dev = 1.0;
                    }

                    grain_gpos[j] = pos;
                    grain_glen[j] = dur * self->base.sr * pit * self->sr_scale;

                    if ((pos + grain_glen[j]) >= size || (pos + grain_glen[j]) < 0)
                    {
                        grain_flags[j] = 0;
                    }

                    grain_phase[j] = 0.0;
                    grain_inc[j] = 1.0 / (dur * self->base.sr);
                    self->dev_factor = (asig_random_uniform(self->random_state) * 2.0 - 1.0) * dev + 1.0;

                    if (grain_flags[j])
                    {
                        grain_flags[j] = particle_grain_mode(
                            self->table,
                            self->env,
                            grain_phase[j],
                            grain_gpos[j],
                            grain_glen[j],
                            grain_inc[j]
                        );
                    }

                    break;
                }
            }
        }

        /* compute active grains */
        for (j = 0; j < self->num; j++)
        {
            if (grain_flags[j])
            {
                phase = grain_phase[j];
                /* compute envelope */
                index = phase * envsize;
                asig_sample source_index = phase * grain_glen[j] + grain_gpos[j];

                if (grain_flags[j] == PARTICLE_GRAIN_VALIDATED)
                {
                    amp = particle_read_validated(envlist, envsize, index);
                    val = particle_read_validated(tablelist, size, source_index) * amp;
                }
                else
                {
                    amp = particle_read(envlist, envsize, index);
                    val = particle_read(tablelist, size, source_index) * amp;
                }

                self->base.samples[i] += val;
                phase += grain_inc[j];

                if (phase >= 1.0)
                {
                    grain_flags[j] = 0;
                }
                else
                {
                    grain_phase[j] = phase;
                }

            }
        }

        flag = 0;
    }
}

static void particle_transform_i(asig_particle *self)
{
    /* The allocator gives each grain plane a disjoint range. */
    asig_sample *restrict grain_gpos = self->gpos;
    asig_sample *restrict grain_glen = self->glen;
    asig_sample *restrict grain_inc = self->inc;
    asig_sample *restrict grain_phase = self->phase;
    asig_sample *restrict grain_amp1 = self->amp1;
    asig_sample *restrict grain_amp2 = self->amp2;
    int *restrict grain_flags = self->flags;
    int *restrict grain_k1 = self->k1;
    int *restrict grain_k2 = self->k2;

    asig_sample dens, inc, index, amp, phase, val, min = 0;
    int i, j, l, l1, flag = 0;
    asig_sample pit = 0, pos = 0, dur = 0, dev = 0, pan = 0;

    const asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;

    const asig_sample *envlist = self->env->data;
    ptrdiff_t envsize = self->env->size;

    dens = self->dens;

    if (dens < 0.0)
    {
        dens = 0.0;
    }

    inc = dens * self->one_on_sr * self->dev_factor;

    for (i = 0; i < self->base.bufsize * (int)self->base.output_count; i++)
    {
        self->base.samples[i] = 0.0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->timer += inc;

        if (self->timer >= 1.0)
        {
            self->timer -= 1.0;
            flag = 1;
        }

        /* need to start a new grain */
        if (flag)
        {
            for (j = 0; j < MAX_GRAINS; j++)
            {
                if (grain_flags[j] == 0)
                {
                    grain_flags[j] = 1;

                    if (j >= self->num)
                    {
                        self->num = j + 1;
                    }

                    if ((self->pitch_stream != NULL) == 0)
                    {
                        pit = self->pitch;
                    }
                    else
                    {
                        pit = self->pitch_stream->data[i];
                    }

                    if ((self->pos_stream != NULL) == 0)
                    {
                        pos = self->pos;
                    }
                    else
                    {
                        pos = self->pos_stream->data[i];
                    }

                    if ((self->dur_stream != NULL) == 0)
                    {
                        dur = self->dur;
                    }
                    else
                    {
                        dur = self->dur_stream->data[i];
                    }

                    if ((self->dev_stream != NULL) == 0)
                    {
                        dev = self->dev;
                    }
                    else
                    {
                        dev = self->dev_stream->data[i];
                    }

                    if ((self->pan_stream != NULL) == 0)
                    {
                        pan = self->pan;
                    }
                    else
                    {
                        pan = self->pan_stream->data[i];
                    }

                    if (pit < 0.0)
                    {
                        pit = -pit;
                    }

                    if (pos < 0.0)
                    {
                        pos = 0.0;
                    }
                    else if (pos >= size)
                    {
                        pos = (asig_sample)size;
                    }

                    if (dur < 0.0001)
                    {
                        dur = 0.0001;
                    }

                    if (dev < 0.0)
                    {
                        dev = 0.0;
                    }
                    else if (dev > 1.0)
                    {
                        dev = 1.0;
                    }

                    if (pan < 0.0)
                    {
                        pan = 0.0;
                    }
                    else if (pan > 1.0)
                    {
                        pan = 1.0;
                    }

                    grain_gpos[j] = pos;
                    grain_glen[j] = dur * self->base.sr * pit * self->sr_scale;

                    if ((pos + grain_glen[j]) >= size || (pos + grain_glen[j]) < 0)
                    {
                        grain_flags[j] = 0;
                    }

                    grain_phase[j] = 0.0;
                    grain_inc[j] = 1.0 / (dur * self->base.sr);
                    self->dev_factor = (asig_random_uniform(self->random_state) * 2.0 - 1.0) * dev + 1.0;

                    if ((int)self->base.output_count == 2)
                    {
                        grain_k1[j] = 0;
                        grain_k2[j] = self->base.bufsize;
                        grain_amp1[j] = GRAIN_SQRT(1.0 - pan);
                        grain_amp2[j] = GRAIN_SQRT(pan);
                    }
                    else
                    {
                        grain_amp1[j] = GRAIN_SQRT(1.0 - pan);
                        grain_amp2[j] = GRAIN_SQRT(pan);
                        min = 0;
                        grain_k1[j] = 0;
                        grain_k2[j] = self->base.bufsize;

                        for (l = (int)self->base.output_count; l > 0; l--)
                        {
                            l1 = l - 1;
                            min = l1 / (asig_sample)(int)self->base.output_count;

                            if (pan > min)
                            {
                                grain_k1[j] = l1 * self->base.bufsize;

                                if (l == (int)self->base.output_count)
                                {
                                    grain_k2[j] = 0;
                                }
                                else
                                {
                                    grain_k2[j] = l * self->base.bufsize;
                                }

                                break;
                            }
                        }
                    }

                    if (grain_flags[j])
                    {
                        grain_flags[j] = particle_grain_mode(
                            self->table,
                            self->env,
                            grain_phase[j],
                            grain_gpos[j],
                            grain_glen[j],
                            grain_inc[j]
                        );
                    }

                    break;
                }
            }
        }

        /* compute active grains */
        for (j = 0; j < self->num; j++)
        {
            if (grain_flags[j])
            {
                phase = grain_phase[j];
                /* compute envelope */
                index = phase * envsize;
                asig_sample source_index = phase * grain_glen[j] + grain_gpos[j];

                if (grain_flags[j] == PARTICLE_GRAIN_VALIDATED)
                {
                    amp = particle_read_validated(envlist, envsize, index);
                    val = particle_read_validated(tablelist, size, source_index) * amp;
                }
                else
                {
                    amp = particle_read(envlist, envsize, index);
                    val = particle_read(tablelist, size, source_index) * amp;
                }

                self->base.samples[i + grain_k1[j]] += val * grain_amp1[j];
                self->base.samples[i + grain_k2[j]] += val * grain_amp2[j];
                phase += grain_inc[j];

                if (phase >= 1.0)
                {
                    grain_flags[j] = 0;
                }
                else
                {
                    grain_phase[j] = phase;
                }

            }
        }

        flag = 0;
    }
}

static void particle_transform_a(asig_particle *self)
{
    /* The allocator gives each grain plane a disjoint range. */
    asig_sample *restrict grain_gpos = self->gpos;
    asig_sample *restrict grain_glen = self->glen;
    asig_sample *restrict grain_inc = self->inc;
    asig_sample *restrict grain_phase = self->phase;
    asig_sample *restrict grain_amp1 = self->amp1;
    asig_sample *restrict grain_amp2 = self->amp2;
    int *restrict grain_flags = self->flags;
    int *restrict grain_k1 = self->k1;
    int *restrict grain_k2 = self->k2;

    asig_sample dens, index, amp, phase, val, min = 0;
    int i, j, l, l1, flag = 0;
    asig_sample pit = 0, pos = 0, dur = 0, dev = 0, pan = 0;

    const asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;

    const asig_sample *envlist = self->env->data;
    ptrdiff_t envsize = self->env->size;

    const asig_sample *density = self->dens_stream->data;

    for (i = 0; i < self->base.bufsize * (int)self->base.output_count; i++)
    {
        self->base.samples[i] = 0.0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (density[i] < 0.0)
        {
            dens = 0.0;
        }
        else
        {
            dens = density[i];
        }

        self->timer += dens * self->one_on_sr * self->dev_factor;

        if (self->timer >= 1.0)
        {
            self->timer -= 1.0;
            flag = 1;
        }

        /* need to start a new grain */
        if (flag)
        {
            for (j = 0; j < MAX_GRAINS; j++)
            {
                if (grain_flags[j] == 0)
                {
                    grain_flags[j] = 1;

                    if (j >= self->num)
                    {
                        self->num = j + 1;
                    }

                    if ((self->pitch_stream != NULL) == 0)
                    {
                        pit = self->pitch;
                    }
                    else
                    {
                        pit = self->pitch_stream->data[i];
                    }

                    if ((self->pos_stream != NULL) == 0)
                    {
                        pos = self->pos;
                    }
                    else
                    {
                        pos = self->pos_stream->data[i];
                    }

                    if ((self->dur_stream != NULL) == 0)
                    {
                        dur = self->dur;
                    }
                    else
                    {
                        dur = self->dur_stream->data[i];
                    }

                    if ((self->dev_stream != NULL) == 0)
                    {
                        dev = self->dev;
                    }
                    else
                    {
                        dev = self->dev_stream->data[i];
                    }

                    if ((self->pan_stream != NULL) == 0)
                    {
                        pan = self->pan;
                    }
                    else
                    {
                        pan = self->pan_stream->data[i];
                    }

                    if (pit < 0.0)
                    {
                        pit = -pit;
                    }

                    if (pos < 0.0)
                    {
                        pos = 0.0;
                    }
                    else if (pos >= size)
                    {
                        pos = (asig_sample)size;
                    }

                    if (dur < 0.0001)
                    {
                        dur = 0.0001;
                    }

                    if (dev < 0.0)
                    {
                        dev = 0.0;
                    }
                    else if (dev > 1.0)
                    {
                        dev = 1.0;
                    }

                    if (pan < 0.0)
                    {
                        pan = 0.0;
                    }
                    else if (pan > 1.0)
                    {
                        pan = 1.0;
                    }

                    grain_gpos[j] = pos;
                    grain_glen[j] = dur * self->base.sr * pit * self->sr_scale;

                    if ((pos + grain_glen[j]) >= size || (pos + grain_glen[j]) < 0)
                    {
                        grain_flags[j] = 0;
                    }

                    grain_phase[j] = 0.0;
                    grain_inc[j] = 1.0 / (dur * self->base.sr);
                    self->dev_factor = (asig_random_uniform(self->random_state) * 2.0 - 1.0) * dev + 1.0;

                    if ((int)self->base.output_count == 2)
                    {
                        grain_k1[j] = 0;
                        grain_k2[j] = self->base.bufsize;
                        grain_amp1[j] = GRAIN_SQRT(1.0 - pan);
                        grain_amp2[j] = GRAIN_SQRT(pan);
                    }
                    else
                    {
                        grain_amp1[j] = GRAIN_SQRT(1.0 - pan);
                        grain_amp2[j] = GRAIN_SQRT(pan);
                        min = 0;
                        grain_k1[j] = 0;
                        grain_k2[j] = self->base.bufsize;

                        for (l = (int)self->base.output_count; l > 0; l--)
                        {
                            l1 = l - 1;
                            min = l1 / (asig_sample)(int)self->base.output_count;

                            if (pan > min)
                            {
                                grain_k1[j] = l1 * self->base.bufsize;

                                if (l == (int)self->base.output_count)
                                {
                                    grain_k2[j] = 0;
                                }
                                else
                                {
                                    grain_k2[j] = l * self->base.bufsize;
                                }

                                break;
                            }
                        }
                    }

                    if (grain_flags[j])
                    {
                        grain_flags[j] = particle_grain_mode(
                            self->table,
                            self->env,
                            grain_phase[j],
                            grain_gpos[j],
                            grain_glen[j],
                            grain_inc[j]
                        );
                    }

                    break;
                }
            }
        }

        /* compute active grains */
        for (j = 0; j < self->num; j++)
        {
            if (grain_flags[j])
            {
                phase = grain_phase[j];
                /* compute envelope */
                index = phase * envsize;
                asig_sample source_index = phase * grain_glen[j] + grain_gpos[j];

                if (grain_flags[j] == PARTICLE_GRAIN_VALIDATED)
                {
                    amp = particle_read_validated(envlist, envsize, index);
                    val = particle_read_validated(tablelist, size, source_index) * amp;
                }
                else
                {
                    amp = particle_read(envlist, envsize, index);
                    val = particle_read(tablelist, size, source_index) * amp;
                }

                self->base.samples[i + grain_k1[j]] += val * grain_amp1[j];
                self->base.samples[i + grain_k2[j]] += val * grain_amp2[j];
                phase += grain_inc[j];

                if (phase >= 1.0)
                {
                    grain_flags[j] = 0;
                }
                else
                {
                    grain_phase[j] = phase;
                }

            }
        }

        flag = 0;
    }
}

static void particle_select_mode(asig_particle *self)
{
    int procmode = (self->dens_stream != NULL);

    switch (procmode)
    {
        case 0:
            if ((int)self->base.output_count == 1)
            {
                self->process = particle_transform_mono_i;
            }
            else
            {
                self->process = particle_transform_i;
            }

            break;

        case 1:
            if ((int)self->base.output_count == 1)
            {
                self->process = particle_transform_mono_a;
            }
            else
            {
                self->process = particle_transform_a;
            }

            break;
    }
}

static void process_callback(void *object)
{
    asig_particle_process(object);
}

asig_status asig_particle_init(
    asig_particle *self,
    double sample_rate,
    int frames,
    const asig_table *table,
    const asig_table *env,
    int channels,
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
    if (!asig_allocator_is_valid(&selected) ||
        !granular_table_valid(table) ||
        !granular_table_valid(env) ||
        !random_state ||
        channels <= 0 ||
        frames <= 0 ||
        channels > INT_MAX / frames)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_multi_output_init(&self->base, sample_rate, frames, (size_t)channels, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->timer = self->dev_factor = 1.0;
    self->sr_scale = 1.0;
    self->num = 0;
    self->one_on_sr = 1.0 / self->base.sr;
    self->dens = 50;
    self->pitch = 1;
    self->pos = 0.0;
    self->dur = 0.1;
    self->dev = 0;
    self->pan = 0.5;
    self->table = table;
    self->env = env;
    self->sr_scale = table->sampling_rate / self->base.sr;
    self->random_state = random_state;
    self->storage = selected.alloc(selected.context, (size_t)MAX_GRAINS * 6 * sizeof(asig_sample));
    self->integer_storage = selected.alloc(selected.context, (size_t)MAX_GRAINS * 3 * sizeof(int));
    if (!self->storage || !self->integer_storage)
    {
        asig_particle_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->storage, 0, (size_t)MAX_GRAINS * 6 * sizeof(asig_sample));
    memset(self->integer_storage, 0, (size_t)MAX_GRAINS * 3 * sizeof(int));
    self->gpos = self->storage + (size_t)MAX_GRAINS * 0;
    self->glen = self->storage + (size_t)MAX_GRAINS * 1;
    self->inc = self->storage + (size_t)MAX_GRAINS * 2;
    self->phase = self->storage + (size_t)MAX_GRAINS * 3;
    self->amp1 = self->storage + (size_t)MAX_GRAINS * 4;
    self->amp2 = self->storage + (size_t)MAX_GRAINS * 5;
    self->flags = self->integer_storage + (size_t)MAX_GRAINS * 0;
    self->k1 = self->integer_storage + (size_t)MAX_GRAINS * 1;
    self->k2 = self->integer_storage + (size_t)MAX_GRAINS * 2;
    particle_select_mode(self);

    return ASIG_OK;
}

asig_status asig_particle_init_from_server(
    asig_particle *self,
    const asig_server *server,
    const asig_table *table,
    const asig_table *env,
    int channels,
    uint32_t *random_state,
    const asig_allocator *allocator
)
{
    return asig_particle_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        table,
        env,
        channels,
        random_state,
        allocator
    );
}

void asig_particle_destroy(asig_particle *self)
{
    if (!self)
    {
        return;
    }

    if (self->storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->storage);
    }

    if (self->integer_storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->integer_storage);
    }

    asig_multi_output_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_particle_process(asig_particle *self)
{
    for (int grain = 0; grain < self->num; grain++)
    {
        if (self->flags[grain])
        {
            self->flags[grain] = particle_grain_mode(
                self->table,
                self->env,
                self->phase[grain],
                self->gpos[grain],
                self->glen[grain],
                self->inc[grain]
            );
        }
    }

    self->process(self);
}

asig_status asig_particle_set_table(asig_particle *self, const asig_table *table)
{
    if (!self || !self->base.samples || !granular_table_valid(table))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->table = table;
    self->sr_scale = table->sampling_rate / self->base.sr;

    return ASIG_OK;
}

asig_status asig_particle_set_env(asig_particle *self, const asig_table *env)
{
    if (!self || !self->base.samples || !granular_table_valid(env))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->env = env;

    return ASIG_OK;
}

asig_status asig_particle_set_dens(asig_particle *self, double value, const asig_stream *source)
{
    if (!self || !self->base.samples || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->dens = value;
    self->dens_stream = source;
    particle_select_mode(self);

    return ASIG_OK;
}

asig_status asig_particle_set_pitch(asig_particle *self, double value, const asig_stream *source)
{
    if (!self || !self->base.samples || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->pitch = value;
    self->pitch_stream = source;
    particle_select_mode(self);

    return ASIG_OK;
}

asig_status asig_particle_set_pos(asig_particle *self, double value, const asig_stream *source)
{
    if (!self || !self->base.samples || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->pos = value;
    self->pos_stream = source;
    particle_select_mode(self);

    return ASIG_OK;
}

asig_status asig_particle_set_dur(asig_particle *self, double value, const asig_stream *source)
{
    if (!self || !self->base.samples || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->dur = value;
    self->dur_stream = source;
    particle_select_mode(self);

    return ASIG_OK;
}

asig_status asig_particle_set_dev(asig_particle *self, double value, const asig_stream *source)
{
    if (!self || !self->base.samples || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->dev = value;
    self->dev_stream = source;
    particle_select_mode(self);

    return ASIG_OK;
}

asig_status asig_particle_set_pan(asig_particle *self, double value, const asig_stream *source)
{
    if (!self || !self->base.samples || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->pan = value;
    self->pan_stream = source;
    particle_select_mode(self);

    return ASIG_OK;
}

