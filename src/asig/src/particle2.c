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

#include "particle2.h"
#include "granular_internal.h"

#include <math.h>
#include <string.h>

/* Sample-precision numerical operations. */
#ifdef ASIG_USE_DOUBLE
#define GRAIN_COS cos
#define GRAIN_POW pow
#define GRAIN_ROUND round
#define GRAIN_SIN sin
#define GRAIN_SQRT sqrt
#else
#define GRAIN_COS cosf
#define GRAIN_POW powf
#define GRAIN_ROUND roundf
#define GRAIN_SIN sinf
#define GRAIN_SQRT sqrtf
#endif // ASIG_USE_DOUBLE

/* Fixed maximum number of concurrent grain slots. */
#define MAX_GRAINS 4096

/* Stagger grain arrays across cache sets instead of repeating a power-of-two stride. */
#define GRAIN_STATE_STRIDE (MAX_GRAINS + 16)

/* Fixed-layout sample state preserves disjoint grain-array accesses. */
typedef struct
{
    asig_sample last_freq[GRAIN_STATE_STRIDE];
    asig_sample last_q[GRAIN_STATE_STRIDE];
    asig_sample last_type[GRAIN_STATE_STRIDE];
    asig_sample x1[GRAIN_STATE_STRIDE];
    asig_sample x2[GRAIN_STATE_STRIDE];
    asig_sample y1[GRAIN_STATE_STRIDE];
    asig_sample y2[GRAIN_STATE_STRIDE];
    asig_sample c[GRAIN_STATE_STRIDE];
    asig_sample w0[GRAIN_STATE_STRIDE];
    asig_sample alpha[GRAIN_STATE_STRIDE];
    asig_sample qcomp[GRAIN_STATE_STRIDE];
    asig_sample b0[GRAIN_STATE_STRIDE];
    asig_sample b1[GRAIN_STATE_STRIDE];
    asig_sample b2[GRAIN_STATE_STRIDE];
    asig_sample a0[GRAIN_STATE_STRIDE];
    asig_sample a1[GRAIN_STATE_STRIDE];
    asig_sample a2[GRAIN_STATE_STRIDE];
    asig_sample gpos[GRAIN_STATE_STRIDE];
    asig_sample glen[GRAIN_STATE_STRIDE];
    asig_sample inc[GRAIN_STATE_STRIDE];
    asig_sample phase[GRAIN_STATE_STRIDE];
    asig_sample amp1[GRAIN_STATE_STRIDE];
    asig_sample amp2[GRAIN_STATE_STRIDE];
} particle2_sample_state;

/* Check a linear interpolation pair together, retaining guarded fallback behavior. */
static inline asig_sample particle2_read(const asig_sample *data, ptrdiff_t size, asig_sample position)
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

static void particle2_compute_coeffs_lp(asig_particle2 *self, int which)
{
    self->b0[which] = self->b2[which] = (1 - self->c[which]) / 2;
    self->b1[which] = 1 - self->c[which];
    self->a0[which] = 1.0 / (1 + self->alpha[which]);
    self->a1[which] = -2 * self->c[which];
    self->a2[which] = 1 - self->alpha[which];
}

static void particle2_compute_coeffs_hp(asig_particle2 *self, int which)
{
    self->b0[which] = self->b2[which] = (1 + self->c[which]) / 2;
    self->b1[which] = -(1 + self->c[which]);
    self->a0[which] = 1.0 / (1 + self->alpha[which]);
    self->a1[which] = -2 * self->c[which];
    self->a2[which] = 1 - self->alpha[which];
}

static void particle2_compute_coeffs_bp(asig_particle2 *self, int which)
{
    self->b0[which] = self->alpha[which];
    self->b1[which] = 0;
    self->b2[which] = -self->alpha[which];
    self->a0[which] = 1.0 / (1 + self->alpha[which]);
    self->a1[which] = -2 * self->c[which];
    self->a2[which] = 1 - self->alpha[which];
}

static void particle2_compute_coeffs_bs(asig_particle2 *self, int which)
{
    self->b0[which] = self->b2[which] = 1;
    self->b1[which] = self->a1[which] = -2 * self->c[which];
    self->a0[which] = 1.0 / (1 + self->alpha[which]);
    self->a2[which] = 1 - self->alpha[which];
}

static void particle2_compute_coeffs_ap(asig_particle2 *self, int which)
{
    self->b0[which] = self->a2[which] = 1 - self->alpha[which];
    self->b1[which] = self->a1[which] = -2 * self->c[which];
    self->b2[which] = 1 + self->alpha[which];
    self->a0[which] = 1.0 / (1 + self->alpha[which]);
}

static void particle2_compute_variables(asig_particle2 *self, asig_sample freq, asig_sample q, int which)
{
    self->w0[which] = freq * self->twopi_over_sr;
    self->c[which] = GRAIN_COS(self->w0[which]);
    self->alpha[which] = GRAIN_SIN(self->w0[which]) / (2 * q);
}

static void particle2_transform_mono_i(asig_particle2 *self)
{
    particle2_sample_state *state = (particle2_sample_state *)self->storage;
    asig_sample dens, inc, index, amp, phase, val, fval;
    int i, j, flag = 0;
    asig_sample pit = 0, pos = 0, dur = 0, dev = 0, filterfreq = 0, filterq = 0, filtertype = 0;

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
                if (self->flags[j] == 0)
                {
                    self->flags[j] = 1;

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

                    if ((self->filterfreq_stream != NULL) == 0)
                    {
                        filterfreq = self->filterfreq;
                    }
                    else
                    {
                        filterfreq = self->filterfreq_stream->data[i];
                    }

                    if ((self->filterq_stream != NULL) == 0)
                    {
                        filterq = self->filterq;
                    }
                    else
                    {
                        filterq = self->filterq_stream->data[i];
                    }

                    if ((self->filtertype_stream != NULL) == 0)
                    {
                        filtertype = self->filtertype;
                    }
                    else
                    {
                        filtertype = self->filtertype_stream->data[i];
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

                    if (filterfreq < 1.0)
                    {
                        filterfreq = 1.0;
                    }
                    else if (filterfreq > self->nyquist)
                    {
                        filterfreq = self->nyquist;
                    }

                    if (filterq < 0.1)
                    {
                        filterq = 0.1;
                    }

                    if (filtertype < 0)
                    {
                        filtertype = 0;
                    }
                    else if (filtertype > 4)
                    {
                        filtertype = 4;
                    }

                    filtertype = GRAIN_ROUND(filtertype);
                    state->gpos[j] = pos;
                    state->glen[j] = dur * self->base.sr * pit * self->sr_scale;

                    if ((pos + state->glen[j]) >= size || (pos + state->glen[j]) < 0)
                    {
                        self->flags[j] = 0;
                    }

                    state->phase[j] = 0.0;
                    state->inc[j] = 1.0 / (dur * self->base.sr);
                    self->dev_factor = (asig_random_uniform(self->random_state) * 2.0 - 1.0) * dev + 1.0;

                    if (filtertype != state->last_type[j] || filterfreq != state->last_freq[j] || filterq != state->last_q[j])
                    {
                        state->last_freq[j] = filterfreq;
                        state->last_q[j] = filterq;
                        state->last_type[j] = filtertype;
                        particle2_compute_variables(self, filterfreq, filterq, j);
                        state->qcomp[j] = 1.0;
                        state->b0[j] = state->b1[j] = state->b2[j] = state->a0[j] = state->a1[j] = state->a2[j] = 0.0;

                        if (filtertype == 0)
                        {
                            particle2_compute_coeffs_lp(self, j);
                        }
                        else if (filtertype == 1)
                        {
                            particle2_compute_coeffs_hp(self, j);
                        }
                        else if (filtertype == 2)
                        {
                            particle2_compute_coeffs_bp(self, j);
                            filterq = filterq < 10.0 ? filterq : 10.0;
                            state->qcomp[j] = GRAIN_POW(10, (filterq - 1) * 0.1);
                        }
                        else if (filtertype == 3)
                        {
                            particle2_compute_coeffs_bs(self, j);
                        }
                        else if (filtertype == 4)
                        {
                            particle2_compute_coeffs_ap(self, j);
                        }

                    }

                    break;
                }
            }
        }

        /* compute active grains */
        for (j = 0; j < self->num; j++)
        {
            if (self->flags[j])
            {
                phase = state->phase[j];
                /* compute envelope */
                index = phase * envsize;
                amp = particle2_read(envlist, envsize, index);

                /* compute sampling */
                index = phase * state->glen[j] + state->gpos[j];
                val = particle2_read(tablelist, size, index);

                /* filtering */
                asig_sample previous_x1 = state->x1[j];
                asig_sample previous_y1 = state->y1[j];
                fval = ((state->b0[j] * val) + (state->b1[j] * previous_x1) +
                    (state->b2[j] * state->x2[j]) - (state->a1[j] * previous_y1) -
                    (state->a2[j] * state->y2[j])) * state->a0[j];
                state->y2[j] = previous_y1;
                state->y1[j] = fval;
                state->x2[j] = previous_x1;
                state->x1[j] = val;
                fval *= state->qcomp[j];

                /* Add to output streams */
                fval *= amp;
                self->base.samples[i] += fval;
                phase += state->inc[j];

                if (phase >= 1.0)
                {
                    self->flags[j] = 0;
                }
                else
                {
                    state->phase[j] = phase;
                }

            }
        }

        flag = 0;
    }
}

static void particle2_transform_mono_a(asig_particle2 *self)
{
    particle2_sample_state *state = (particle2_sample_state *)self->storage;
    asig_sample dens, index, amp, phase, val, fval;
    int i, j, flag = 0;
    asig_sample pit = 0, pos = 0, dur = 0, dev = 0, filterfreq = 0, filterq = 0, filtertype = 0;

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
                if (self->flags[j] == 0)
                {
                    self->flags[j] = 1;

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

                    if ((self->filterfreq_stream != NULL) == 0)
                    {
                        filterfreq = self->filterfreq;
                    }
                    else
                    {
                        filterfreq = self->filterfreq_stream->data[i];
                    }

                    if ((self->filterq_stream != NULL) == 0)
                    {
                        filterq = self->filterq;
                    }
                    else
                    {
                        filterq = self->filterq_stream->data[i];
                    }

                    if ((self->filtertype_stream != NULL) == 0)
                    {
                        filtertype = self->filtertype;
                    }
                    else
                    {
                        filtertype = self->filtertype_stream->data[i];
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

                    if (filterfreq < 1.0)
                    {
                        filterfreq = 1.0;
                    }
                    else if (filterfreq > self->nyquist)
                    {
                        filterfreq = self->nyquist;
                    }

                    if (filterq < 0.1)
                    {
                        filterq = 0.1;
                    }

                    if (filtertype < 0)
                    {
                        filtertype = 0;
                    }
                    else if (filtertype > 4)
                    {
                        filtertype = 4;
                    }

                    filtertype = GRAIN_ROUND(filtertype);
                    state->gpos[j] = pos;
                    state->glen[j] = dur * self->base.sr * pit * self->sr_scale;

                    if ((pos + state->glen[j]) >= size || (pos + state->glen[j]) < 0)
                    {
                        self->flags[j] = 0;
                    }

                    state->phase[j] = 0.0;
                    state->inc[j] = 1.0 / (dur * self->base.sr);
                    self->dev_factor = (asig_random_uniform(self->random_state) * 2.0 - 1.0) * dev + 1.0;

                    if (filtertype != state->last_type[j] || filterfreq != state->last_freq[j] || filterq != state->last_q[j])
                    {
                        state->last_freq[j] = filterfreq;
                        state->last_q[j] = filterq;
                        state->last_type[j] = filtertype;
                        particle2_compute_variables(self, filterfreq, filterq, j);
                        state->qcomp[j] = 1.0;
                        state->b0[j] = state->b1[j] = state->b2[j] = state->a0[j] = state->a1[j] = state->a2[j] = 0.0;

                        if (filtertype == 0)
                        {
                            particle2_compute_coeffs_lp(self, j);
                        }
                        else if (filtertype == 1)
                        {
                            particle2_compute_coeffs_hp(self, j);
                        }
                        else if (filtertype == 2)
                        {
                            particle2_compute_coeffs_bp(self, j);
                            filterq = filterq < 10.0 ? filterq : 10.0;
                            state->qcomp[j] = GRAIN_POW(10, (filterq - 1) * 0.1);
                        }
                        else if (filtertype == 3)
                        {
                            particle2_compute_coeffs_bs(self, j);
                        }
                        else if (filtertype == 4)
                        {
                            particle2_compute_coeffs_ap(self, j);
                        }

                    }

                    break;
                }
            }
        }

        /* compute active grains */
        for (j = 0; j < self->num; j++)
        {
            if (self->flags[j])
            {
                phase = state->phase[j];
                /* compute envelope */
                index = phase * envsize;
                amp = particle2_read(envlist, envsize, index);

                /* compute sampling */
                index = phase * state->glen[j] + state->gpos[j];
                val = particle2_read(tablelist, size, index);

                /* filtering */
                asig_sample previous_x1 = state->x1[j];
                asig_sample previous_y1 = state->y1[j];
                fval = ((state->b0[j] * val) + (state->b1[j] * previous_x1) +
                    (state->b2[j] * state->x2[j]) - (state->a1[j] * previous_y1) -
                    (state->a2[j] * state->y2[j])) * state->a0[j];
                state->y2[j] = previous_y1;
                state->y1[j] = fval;
                state->x2[j] = previous_x1;
                state->x1[j] = val;
                fval *= state->qcomp[j];

                /* Add to output streams */
                fval *= amp;
                self->base.samples[i] += fval;
                phase += state->inc[j];

                if (phase >= 1.0)
                {
                    self->flags[j] = 0;
                }
                else
                {
                    state->phase[j] = phase;
                }

            }
        }

        flag = 0;
    }
}

static void particle2_transform_i(asig_particle2 *self)
{
    particle2_sample_state *state = (particle2_sample_state *)self->storage;
    asig_sample dens, inc, index, amp, phase, val, fval, min = 0;
    int i, j, l, l1, flag = 0;
    asig_sample pit = 0, pos = 0, dur = 0, dev = 0, pan = 0, filterfreq = 0, filterq = 0, filtertype = 0;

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
                if (self->flags[j] == 0)
                {
                    self->flags[j] = 1;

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

                    if ((self->filterfreq_stream != NULL) == 0)
                    {
                        filterfreq = self->filterfreq;
                    }
                    else
                    {
                        filterfreq = self->filterfreq_stream->data[i];
                    }

                    if ((self->filterq_stream != NULL) == 0)
                    {
                        filterq = self->filterq;
                    }
                    else
                    {
                        filterq = self->filterq_stream->data[i];
                    }

                    if ((self->filtertype_stream != NULL) == 0)
                    {
                        filtertype = self->filtertype;
                    }
                    else
                    {
                        filtertype = self->filtertype_stream->data[i];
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

                    if (filterfreq < 1.0)
                    {
                        filterfreq = 1.0;
                    }
                    else if (filterfreq > self->nyquist)
                    {
                        filterfreq = self->nyquist;
                    }

                    if (filterq < 0.1)
                    {
                        filterq = 0.1;
                    }

                    if (filtertype < 0)
                    {
                        filtertype = 0;
                    }
                    else if (filtertype > 4)
                    {
                        filtertype = 4;
                    }

                    filtertype = GRAIN_ROUND(filtertype);
                    state->gpos[j] = pos;
                    state->glen[j] = dur * self->base.sr * pit * self->sr_scale;

                    if ((pos + state->glen[j]) >= size || (pos + state->glen[j]) < 0)
                    {
                        self->flags[j] = 0;
                    }

                    state->phase[j] = 0.0;
                    state->inc[j] = 1.0 / (dur * self->base.sr);
                    self->dev_factor = (asig_random_uniform(self->random_state) * 2.0 - 1.0) * dev + 1.0;

                    if ((int)self->base.output_count == 2)
                    {
                        self->k1[j] = 0;
                        self->k2[j] = self->base.bufsize;
                        state->amp1[j] = GRAIN_SQRT(1.0 - pan);
                        state->amp2[j] = GRAIN_SQRT(pan);
                    }
                    else
                    {
                        state->amp1[j] = GRAIN_SQRT(1.0 - pan);
                        state->amp2[j] = GRAIN_SQRT(pan);
                        min = 0;
                        self->k1[j] = 0;
                        self->k2[j] = self->base.bufsize;

                        for (l = (int)self->base.output_count; l > 0; l--)
                        {
                            l1 = l - 1;
                            min = l1 / (asig_sample)(int)self->base.output_count;

                            if (pan > min)
                            {
                                self->k1[j] = l1 * self->base.bufsize;

                                if (l == (int)self->base.output_count)
                                {
                                    self->k2[j] = 0;
                                }
                                else
                                {
                                    self->k2[j] = l * self->base.bufsize;
                                }

                                break;
                            }
                        }
                    }

                    if (filtertype != state->last_type[j] || filterfreq != state->last_freq[j] || filterq != state->last_q[j])
                    {
                        state->last_freq[j] = filterfreq;
                        state->last_q[j] = filterq;
                        state->last_type[j] = filtertype;
                        particle2_compute_variables(self, filterfreq, filterq, j);
                        state->qcomp[j] = 1.0;
                        state->b0[j] = state->b1[j] = state->b2[j] = state->a0[j] = state->a1[j] = state->a2[j] = 0.0;

                        if (filtertype == 0)
                        {
                            particle2_compute_coeffs_lp(self, j);
                        }
                        else if (filtertype == 1)
                        {
                            particle2_compute_coeffs_hp(self, j);
                        }
                        else if (filtertype == 2)
                        {
                            particle2_compute_coeffs_bp(self, j);
                            filterq = filterq < 10.0 ? filterq : 10.0;
                            state->qcomp[j] = GRAIN_POW(10, (filterq - 1) * 0.1);
                        }
                        else if (filtertype == 3)
                        {
                            particle2_compute_coeffs_bs(self, j);
                        }
                        else if (filtertype == 4)
                        {
                            particle2_compute_coeffs_ap(self, j);
                        }

                    }

                    break;
                }
            }
        }

        /* compute active grains */
        for (j = 0; j < self->num; j++)
        {
            if (self->flags[j])
            {
                phase = state->phase[j];
                /* compute envelope */
                index = phase * envsize;
                amp = particle2_read(envlist, envsize, index);

                /* compute sampling */
                index = phase * state->glen[j] + state->gpos[j];
                val = particle2_read(tablelist, size, index);

                /* filtering */
                asig_sample previous_x1 = state->x1[j];
                asig_sample previous_y1 = state->y1[j];
                fval = ((state->b0[j] * val) + (state->b1[j] * previous_x1) +
                    (state->b2[j] * state->x2[j]) - (state->a1[j] * previous_y1) -
                    (state->a2[j] * state->y2[j])) * state->a0[j];
                state->y2[j] = previous_y1;
                state->y1[j] = fval;
                state->x2[j] = previous_x1;
                state->x1[j] = val;
                fval *= state->qcomp[j];

                /* Add to output streams */
                fval *= amp;
                self->base.samples[i + self->k1[j]] += fval * state->amp1[j];
                self->base.samples[i + self->k2[j]] += fval * state->amp2[j];
                phase += state->inc[j];

                if (phase >= 1.0)
                {
                    self->flags[j] = 0;
                }
                else
                {
                    state->phase[j] = phase;
                }

            }
        }

        flag = 0;
    }
}

static void particle2_transform_a(asig_particle2 *self)
{
    particle2_sample_state *state = (particle2_sample_state *)self->storage;
    asig_sample dens, index, amp, phase, val, fval, min = 0;
    int i, j, l, l1, flag = 0;
    asig_sample pit = 0, pos = 0, dur = 0, dev = 0, pan = 0, filterfreq = 0, filterq = 0, filtertype = 0;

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
                if (self->flags[j] == 0)
                {
                    self->flags[j] = 1;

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

                    if ((self->filterfreq_stream != NULL) == 0)
                    {
                        filterfreq = self->filterfreq;
                    }
                    else
                    {
                        filterfreq = self->filterfreq_stream->data[i];
                    }

                    if ((self->filterq_stream != NULL) == 0)
                    {
                        filterq = self->filterq;
                    }
                    else
                    {
                        filterq = self->filterq_stream->data[i];
                    }

                    if ((self->filtertype_stream != NULL) == 0)
                    {
                        filtertype = self->filtertype;
                    }
                    else
                    {
                        filtertype = self->filtertype_stream->data[i];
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

                    if (filterfreq < 1.0)
                    {
                        filterfreq = 1.0;
                    }
                    else if (filterfreq > self->nyquist)
                    {
                        filterfreq = self->nyquist;
                    }

                    if (filterq < 0.1)
                    {
                        filterq = 0.1;
                    }

                    if (filtertype < 0)
                    {
                        filtertype = 0;
                    }
                    else if (filtertype > 4)
                    {
                        filtertype = 4;
                    }

                    filtertype = GRAIN_ROUND(filtertype);
                    state->gpos[j] = pos;
                    state->glen[j] = dur * self->base.sr * pit * self->sr_scale;

                    if ((pos + state->glen[j]) >= size || (pos + state->glen[j]) < 0)
                    {
                        self->flags[j] = 0;
                    }

                    state->phase[j] = 0.0;
                    state->inc[j] = 1.0 / (dur * self->base.sr);
                    self->dev_factor = (asig_random_uniform(self->random_state) * 2.0 - 1.0) * dev + 1.0;

                    if ((int)self->base.output_count == 2)
                    {
                        self->k1[j] = 0;
                        self->k2[j] = self->base.bufsize;
                        state->amp1[j] = GRAIN_SQRT(1.0 - pan);
                        state->amp2[j] = GRAIN_SQRT(pan);
                    }
                    else
                    {
                        state->amp1[j] = GRAIN_SQRT(1.0 - pan);
                        state->amp2[j] = GRAIN_SQRT(pan);
                        min = 0;
                        self->k1[j] = 0;
                        self->k2[j] = self->base.bufsize;

                        for (l = (int)self->base.output_count; l > 0; l--)
                        {
                            l1 = l - 1;
                            min = l1 / (asig_sample)(int)self->base.output_count;

                            if (pan > min)
                            {
                                self->k1[j] = l1 * self->base.bufsize;

                                if (l == (int)self->base.output_count)
                                {
                                    self->k2[j] = 0;
                                }
                                else
                                {
                                    self->k2[j] = l * self->base.bufsize;
                                }

                                break;
                            }
                        }
                    }

                    if (filtertype != state->last_type[j] || filterfreq != state->last_freq[j] || filterq != state->last_q[j])
                    {
                        state->last_freq[j] = filterfreq;
                        state->last_q[j] = filterq;
                        state->last_type[j] = filtertype;
                        particle2_compute_variables(self, filterfreq, filterq, j);
                        state->qcomp[j] = 1.0;
                        state->b0[j] = state->b1[j] = state->b2[j] = state->a0[j] = state->a1[j] = state->a2[j] = 0.0;

                        if (filtertype == 0)
                        {
                            particle2_compute_coeffs_lp(self, j);
                        }
                        else if (filtertype == 1)
                        {
                            particle2_compute_coeffs_hp(self, j);
                        }
                        else if (filtertype == 2)
                        {
                            particle2_compute_coeffs_bp(self, j);
                            filterq = filterq < 10.0 ? filterq : 10.0;
                            state->qcomp[j] = GRAIN_POW(10, (filterq - 1) * 0.1);
                        }
                        else if (filtertype == 3)
                        {
                            particle2_compute_coeffs_bs(self, j);
                        }
                        else if (filtertype == 4)
                        {
                            particle2_compute_coeffs_ap(self, j);
                        }

                    }

                    break;
                }
            }
        }

        /* compute active grains */
        for (j = 0; j < self->num; j++)
        {
            if (self->flags[j])
            {
                phase = state->phase[j];
                /* compute envelope */
                index = phase * envsize;
                amp = particle2_read(envlist, envsize, index);

                /* compute sampling */
                index = phase * state->glen[j] + state->gpos[j];
                val = particle2_read(tablelist, size, index);

                /* filtering */
                asig_sample previous_x1 = state->x1[j];
                asig_sample previous_y1 = state->y1[j];
                fval = ((state->b0[j] * val) + (state->b1[j] * previous_x1) +
                    (state->b2[j] * state->x2[j]) - (state->a1[j] * previous_y1) -
                    (state->a2[j] * state->y2[j])) * state->a0[j];
                state->y2[j] = previous_y1;
                state->y1[j] = fval;
                state->x2[j] = previous_x1;
                state->x1[j] = val;
                fval *= state->qcomp[j];

                /* Add to output streams */
                fval *= amp;
                self->base.samples[i + self->k1[j]] += fval * state->amp1[j];
                self->base.samples[i + self->k2[j]] += fval * state->amp2[j];
                phase += state->inc[j];

                if (phase >= 1.0)
                {
                    self->flags[j] = 0;
                }
                else
                {
                    state->phase[j] = phase;
                }

            }
        }

        flag = 0;
    }
}

static void particle2_select_mode(asig_particle2 *self)
{
    int procmode = (self->dens_stream != NULL);

    switch (procmode)
    {
        case 0:
            if ((int)self->base.output_count == 1)
            {
                self->process = particle2_transform_mono_i;
            }
            else
            {
                self->process = particle2_transform_i;
            }

            break;

        case 1:
            if ((int)self->base.output_count == 1)
            {
                self->process = particle2_transform_mono_a;
            }
            else
            {
                self->process = particle2_transform_a;
            }

            break;
    }
}

static void process_callback(void *object)
{
    asig_particle2_process(object);
}

asig_status asig_particle2_init(
    asig_particle2 *self,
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
    self->nyquist = (asig_sample)self->base.sr * 0.49;
    self->twopi_over_sr = 6.283185307179586476925286766559 / (asig_sample)self->base.sr;
    self->dens = 50;
    self->pitch = 1;
    self->pos = 0.0;
    self->dur = 0.1;
    self->dev = 0;
    self->pan = 0.5;
    self->filterq = 0.7;
    self->filtertype = 0;
    self->filterfreq = self->nyquist;
    self->table = table;
    self->env = env;
    self->sr_scale = table->sampling_rate / self->base.sr;
    self->random_state = random_state;
    self->storage = selected.alloc(selected.context, sizeof(particle2_sample_state));
    self->integer_storage = selected.alloc(selected.context, (size_t)MAX_GRAINS * 3 * sizeof(int));
    if (!self->storage || !self->integer_storage)
    {
        asig_particle2_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    particle2_sample_state *state = (particle2_sample_state *)self->storage;
    memset(self->storage, 0, sizeof(particle2_sample_state));
    memset(self->integer_storage, 0, (size_t)MAX_GRAINS * 3 * sizeof(int));
    self->last_freq = state->last_freq;
    self->last_q = state->last_q;
    self->last_type = state->last_type;
    self->x1 = state->x1;
    self->x2 = state->x2;
    self->y1 = state->y1;
    self->y2 = state->y2;
    self->c = state->c;
    self->w0 = state->w0;
    self->alpha = state->alpha;
    self->qcomp = state->qcomp;
    self->b0 = state->b0;
    self->b1 = state->b1;
    self->b2 = state->b2;
    self->a0 = state->a0;
    self->a1 = state->a1;
    self->a2 = state->a2;
    self->gpos = state->gpos;
    self->glen = state->glen;
    self->inc = state->inc;
    self->phase = state->phase;
    self->amp1 = state->amp1;
    self->amp2 = state->amp2;
    self->flags = self->integer_storage + (size_t)MAX_GRAINS * 0;
    self->k1 = self->integer_storage + (size_t)MAX_GRAINS * 1;
    self->k2 = self->integer_storage + (size_t)MAX_GRAINS * 2;
    for (int i = 0; i < MAX_GRAINS; i++)
    {
        self->last_type[i] = -1;
        self->qcomp[i] = 1;
    }
    particle2_select_mode(self);

    return ASIG_OK;
}

asig_status asig_particle2_init_from_server(
    asig_particle2 *self,
    const asig_server *server,
    const asig_table *table,
    const asig_table *env,
    int channels,
    uint32_t *random_state,
    const asig_allocator *allocator
)
{
    return asig_particle2_init(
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

void asig_particle2_destroy(asig_particle2 *self)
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

void asig_particle2_process(asig_particle2 *self)
{
    self->process(self);
}

asig_status asig_particle2_set_table(asig_particle2 *self, const asig_table *table)
{
    if (!self || !self->base.samples || !granular_table_valid(table))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->table = table;
    self->sr_scale = table->sampling_rate / self->base.sr;

    return ASIG_OK;
}

asig_status asig_particle2_set_env(asig_particle2 *self, const asig_table *env)
{
    if (!self || !self->base.samples || !granular_table_valid(env))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->env = env;

    return ASIG_OK;
}

asig_status asig_particle2_set_dens(asig_particle2 *self, double value, const asig_stream *source)
{
    if (!self || !self->base.samples || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->dens = value;
    self->dens_stream = source;
    particle2_select_mode(self);

    return ASIG_OK;
}

asig_status asig_particle2_set_pitch(asig_particle2 *self, double value, const asig_stream *source)
{
    if (!self || !self->base.samples || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->pitch = value;
    self->pitch_stream = source;
    particle2_select_mode(self);

    return ASIG_OK;
}

asig_status asig_particle2_set_pos(asig_particle2 *self, double value, const asig_stream *source)
{
    if (!self || !self->base.samples || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->pos = value;
    self->pos_stream = source;
    particle2_select_mode(self);

    return ASIG_OK;
}

asig_status asig_particle2_set_dur(asig_particle2 *self, double value, const asig_stream *source)
{
    if (!self || !self->base.samples || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->dur = value;
    self->dur_stream = source;
    particle2_select_mode(self);

    return ASIG_OK;
}

asig_status asig_particle2_set_dev(asig_particle2 *self, double value, const asig_stream *source)
{
    if (!self || !self->base.samples || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->dev = value;
    self->dev_stream = source;
    particle2_select_mode(self);

    return ASIG_OK;
}

asig_status asig_particle2_set_pan(asig_particle2 *self, double value, const asig_stream *source)
{
    if (!self || !self->base.samples || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->pan = value;
    self->pan_stream = source;
    particle2_select_mode(self);

    return ASIG_OK;
}

asig_status asig_particle2_set_filterq(asig_particle2 *self, double value, const asig_stream *source)
{
    if (!self || !self->base.samples || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->filterq = value;
    self->filterq_stream = source;
    particle2_select_mode(self);

    return ASIG_OK;
}

asig_status asig_particle2_set_filtertype(asig_particle2 *self, double value, const asig_stream *source)
{
    if (!self || !self->base.samples || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->filtertype = value;
    self->filtertype_stream = source;
    particle2_select_mode(self);

    return ASIG_OK;
}

asig_status asig_particle2_set_filterfreq(asig_particle2 *self, double value, const asig_stream *source)
{
    if (!self || !self->base.samples || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->filterfreq = value;
    self->filterfreq_stream = source;
    particle2_select_mode(self);

    return ASIG_OK;
}

