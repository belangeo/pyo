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

#include "granulator.h"
#include "cache_layout_internal.h"
#include "granular_internal.h"

#include <math.h>
#include <string.h>

static void granulator_transform_iii(asig_granulator *self)
{
    asig_sample val, x, x1, inc, index, fpart, amp, ppos;
    int i, j;
    ptrdiff_t ipart;

    const asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;

    const asig_sample *envlist = self->env->data;
    ptrdiff_t envsize = self->env->size;

    asig_sample pit = self->pitch;
    asig_sample pos = self->pos;
    asig_sample dur = self->dur;

    inc = pit * (1.0 / self->basedur) / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = 0.0;
        self->pointer_pos += inc;

        if (self->pointer_pos < 0.0)
        {
            self->pointer_pos += 1.0;
        }
        else if (self->pointer_pos >= 1.0)
        {
            self->pointer_pos -= 1.0;
        }

        if (self->pointer_pos < 0.0 || self->pointer_pos >= 1.0)
        {
            self->pointer_pos = fmod(self->pointer_pos, 1.0);
            if (self->pointer_pos < 0.0)
            {
                self->pointer_pos += 1.0;
            }

            /* Negative remainders can round up to the endpoint. */
            if (self->pointer_pos >= 1.0)
            {
                self->pointer_pos = 0.0;
            }

        }

        for (j = 0; j < self->ngrains; j++)
        {
            ppos = self->pointer_pos + self->gphase[j];

            if (ppos >= 1.0)
            {
                ppos -= 1.0;
            }

            // compute envelope
            index = ppos * envsize;
            ipart = granular_index(index);
            fpart = index - ipart;
            x = granular_sample(envlist, (size_t)envsize, ipart);
            x1 = granular_sample(envlist, (size_t)envsize, ipart + 1);
            amp = x + (x1 - x) * fpart;

            if (ppos < self->lastppos[j])
            {
                self->start_pos[j] = pos;
                self->gsize[j] = dur * self->base.sr * self->sr_scale;
            }

            self->lastppos[j] = ppos;

            // compute sampling
            index = ppos * self->gsize[j] + self->start_pos[j];

            if (index >= 0 && index < size)
            {
                ipart = granular_index(index);
                fpart = index - ipart;
                x = granular_sample(tablelist, (size_t)size, ipart);
                x1 = granular_sample(tablelist, (size_t)size, ipart + 1);
                val = x + (x1 - x) * fpart;
            }
            else
            {
                val = 0.0;
            }

            self->base.data[i] += (val * amp);
        }
    }
}

static void granulator_transform_aii(asig_granulator *self)
{
    asig_sample val, x, x1, inc, index, fpart, amp, ppos, frtosamps;
    int i, j;
    ptrdiff_t ipart;

    const asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;

    const asig_sample *envlist = self->env->data;
    ptrdiff_t envsize = self->env->size;

    const asig_sample *pit = self->pitch_stream->data;
    asig_sample pos = self->pos;
    asig_sample dur = self->dur;

    frtosamps = (1.0 / self->basedur) / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = 0.0;
        inc = pit[i] * frtosamps;
        self->pointer_pos += inc;

        if (self->pointer_pos < 0.0)
        {
            self->pointer_pos += 1.0;
        }
        else if (self->pointer_pos >= 1.0)
        {
            self->pointer_pos -= 1.0;
        }

        if (self->pointer_pos < 0.0 || self->pointer_pos >= 1.0)
        {
            self->pointer_pos = fmod(self->pointer_pos, 1.0);
            if (self->pointer_pos < 0.0)
            {
                self->pointer_pos += 1.0;
            }

            /* Negative remainders can round up to the endpoint. */
            if (self->pointer_pos >= 1.0)
            {
                self->pointer_pos = 0.0;
            }

        }

        for (j = 0; j < self->ngrains; j++)
        {
            ppos = self->pointer_pos + self->gphase[j];

            if (ppos >= 1.0)
            {
                ppos -= 1.0;
            }

            // compute envelope
            index = ppos * envsize;
            ipart = granular_index(index);
            fpart = index - ipart;
            x = granular_sample(envlist, (size_t)envsize, ipart);
            x1 = granular_sample(envlist, (size_t)envsize, ipart + 1);
            amp = x + (x1 - x) * fpart;

            if (ppos < self->lastppos[j])
            {
                self->start_pos[j] = pos;
                self->gsize[j] = dur * self->base.sr * self->sr_scale;
            }

            self->lastppos[j] = ppos;

            // compute sampling
            index = ppos * self->gsize[j] + self->start_pos[j];

            if (index >= 0 && index < size)
            {
                ipart = granular_index(index);
                fpart = index - ipart;
                x = granular_sample(tablelist, (size_t)size, ipart);
                x1 = granular_sample(tablelist, (size_t)size, ipart + 1);
                val = x + (x1 - x) * fpart;
            }
            else
            {
                val = 0.0;
            }

            self->base.data[i] += (val * amp);
        }
    }
}

static void granulator_transform_iai(asig_granulator *self)
{
    asig_sample val, x, x1, inc, index, fpart, amp, ppos;
    int i, j;
    ptrdiff_t ipart;

    const asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;

    const asig_sample *envlist = self->env->data;
    ptrdiff_t envsize = self->env->size;

    asig_sample pit = self->pitch;
    const asig_sample *pos = self->pos_stream->data;
    asig_sample dur = self->dur;

    inc = pit * (1.0 / self->basedur) / self->base.sr;

    asig_sample gsize = dur * self->base.sr * self->sr_scale;

    for (j = 0; j < self->ngrains; j++)
    {
        self->gsize[j] = gsize;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = 0.0;
        self->pointer_pos += inc;

        if (self->pointer_pos < 0.0)
        {
            self->pointer_pos += 1.0;
        }
        else if (self->pointer_pos >= 1.0)
        {
            self->pointer_pos -= 1.0;
        }

        if (self->pointer_pos < 0.0 || self->pointer_pos >= 1.0)
        {
            self->pointer_pos = fmod(self->pointer_pos, 1.0);
            if (self->pointer_pos < 0.0)
            {
                self->pointer_pos += 1.0;
            }

            /* Negative remainders can round up to the endpoint. */
            if (self->pointer_pos >= 1.0)
            {
                self->pointer_pos = 0.0;
            }

        }

        for (j = 0; j < self->ngrains; j++)
        {
            ppos = self->pointer_pos + self->gphase[j];

            if (ppos >= 1.0)
            {
                ppos -= 1.0;
            }

            // compute envelope
            index = ppos * envsize;
            ipart = granular_index(index);
            fpart = index - ipart;
            x = granular_sample(envlist, (size_t)envsize, ipart);
            x1 = granular_sample(envlist, (size_t)envsize, ipart + 1);
            amp = x + (x1 - x) * fpart;

            if (ppos < self->lastppos[j])
            {
                self->start_pos[j] = pos[i];
            }

            self->lastppos[j] = ppos;

            // compute sampling
            index = ppos * self->gsize[j] + self->start_pos[j];

            if (index >= 0 && index < size)
            {
                ipart = granular_index(index);
                fpart = index - ipart;
                x = granular_sample(tablelist, (size_t)size, ipart);
                x1 = granular_sample(tablelist, (size_t)size, ipart + 1);
                val = x + (x1 - x) * fpart;
            }
            else
            {
                val = 0.0;
            }

            self->base.data[i] += (val * amp);
        }
    }
}

static void granulator_transform_aai(asig_granulator *self)
{
    asig_sample val, x, x1, inc, index, fpart, amp, ppos, frtosamps;
    int i, j;
    ptrdiff_t ipart;

    const asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;

    const asig_sample *envlist = self->env->data;
    ptrdiff_t envsize = self->env->size;

    const asig_sample *pit = self->pitch_stream->data;
    const asig_sample *pos = self->pos_stream->data;
    asig_sample dur = self->dur;

    frtosamps = (1.0 / self->basedur) / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = 0.0;
        inc = pit[i] * frtosamps;
        self->pointer_pos += inc;

        if (self->pointer_pos < 0.0)
        {
            self->pointer_pos += 1.0;
        }
        else if (self->pointer_pos >= 1.0)
        {
            self->pointer_pos -= 1.0;
        }

        if (self->pointer_pos < 0.0 || self->pointer_pos >= 1.0)
        {
            self->pointer_pos = fmod(self->pointer_pos, 1.0);
            if (self->pointer_pos < 0.0)
            {
                self->pointer_pos += 1.0;
            }

            /* Negative remainders can round up to the endpoint. */
            if (self->pointer_pos >= 1.0)
            {
                self->pointer_pos = 0.0;
            }

        }

        for (j = 0; j < self->ngrains; j++)
        {
            ppos = self->pointer_pos + self->gphase[j];

            if (ppos >= 1.0)
            {
                ppos -= 1.0;
            }

            // compute envelope
            index = ppos * envsize;
            ipart = granular_index(index);
            fpart = index - ipart;
            x = granular_sample(envlist, (size_t)envsize, ipart);
            x1 = granular_sample(envlist, (size_t)envsize, ipart + 1);
            amp = x + (x1 - x) * fpart;

            if (ppos < self->lastppos[j])
            {
                self->start_pos[j] = pos[i];
                self->gsize[j] = dur * self->base.sr * self->sr_scale;
            }

            self->lastppos[j] = ppos;

            // compute sampling
            index = ppos * self->gsize[j] + self->start_pos[j];

            if (index >= 0 && index < size)
            {
                ipart = granular_index(index);
                fpart = index - ipart;
                x = granular_sample(tablelist, (size_t)size, ipart);
                x1 = granular_sample(tablelist, (size_t)size, ipart + 1);
                val = x + (x1 - x) * fpart;
            }
            else
            {
                val = 0.0;
            }

            self->base.data[i] += (val * amp);
        }
    }
}

static void granulator_transform_iia(asig_granulator *self)
{
    asig_sample val, x, x1, inc, index, fpart, amp, ppos;
    int i, j;
    ptrdiff_t ipart;

    const asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;

    const asig_sample *envlist = self->env->data;
    ptrdiff_t envsize = self->env->size;

    asig_sample pit = self->pitch;
    asig_sample pos = self->pos;
    const asig_sample *dur = self->dur_stream->data;

    inc = pit * (1.0 / self->basedur) / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = 0.0;
        self->pointer_pos += inc;

        if (self->pointer_pos < 0.0)
        {
            self->pointer_pos += 1.0;
        }
        else if (self->pointer_pos >= 1.0)
        {
            self->pointer_pos -= 1.0;
        }

        if (self->pointer_pos < 0.0 || self->pointer_pos >= 1.0)
        {
            self->pointer_pos = fmod(self->pointer_pos, 1.0);
            if (self->pointer_pos < 0.0)
            {
                self->pointer_pos += 1.0;
            }

            /* Negative remainders can round up to the endpoint. */
            if (self->pointer_pos >= 1.0)
            {
                self->pointer_pos = 0.0;
            }

        }

        for (j = 0; j < self->ngrains; j++)
        {
            ppos = self->pointer_pos + self->gphase[j];

            if (ppos >= 1.0)
            {
                ppos -= 1.0;
            }

            // compute envelope
            index = ppos * envsize;
            ipart = granular_index(index);
            fpart = index - ipart;
            x = granular_sample(envlist, (size_t)envsize, ipart);
            x1 = granular_sample(envlist, (size_t)envsize, ipart + 1);
            amp = x + (x1 - x) * fpart;

            if (ppos < self->lastppos[j])
            {
                self->start_pos[j] = pos;
                self->gsize[j] = dur[i] * self->base.sr * self->sr_scale;
            }

            self->lastppos[j] = ppos;

            // compute sampling
            index = ppos * self->gsize[j] + self->start_pos[j];

            if (index >= 0 && index < size)
            {
                ipart = granular_index(index);
                fpart = index - ipart;
                x = granular_sample(tablelist, (size_t)size, ipart);
                x1 = granular_sample(tablelist, (size_t)size, ipart + 1);
                val = x + (x1 - x) * fpart;
            }
            else
            {
                val = 0.0;
            }

            self->base.data[i] += (val * amp);
        }
    }
}

static void granulator_transform_aia(asig_granulator *self)
{
    asig_sample val, x, x1, inc, index, fpart, amp, ppos, frtosamps;
    int i, j;
    ptrdiff_t ipart;

    const asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;

    const asig_sample *envlist = self->env->data;
    ptrdiff_t envsize = self->env->size;

    const asig_sample *pit = self->pitch_stream->data;
    asig_sample pos = self->pos;
    const asig_sample *dur = self->dur_stream->data;

    frtosamps = (1.0 / self->basedur) / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = 0.0;
        inc = pit[i] * frtosamps;
        self->pointer_pos += inc;

        if (self->pointer_pos < 0.0)
        {
            self->pointer_pos += 1.0;
        }
        else if (self->pointer_pos >= 1.0)
        {
            self->pointer_pos -= 1.0;
        }

        if (self->pointer_pos < 0.0 || self->pointer_pos >= 1.0)
        {
            self->pointer_pos = fmod(self->pointer_pos, 1.0);
            if (self->pointer_pos < 0.0)
            {
                self->pointer_pos += 1.0;
            }

            /* Negative remainders can round up to the endpoint. */
            if (self->pointer_pos >= 1.0)
            {
                self->pointer_pos = 0.0;
            }

        }

        for (j = 0; j < self->ngrains; j++)
        {
            ppos = self->pointer_pos + self->gphase[j];

            if (ppos >= 1.0)
            {
                ppos -= 1.0;
            }

            // compute envelope
            index = ppos * envsize;
            ipart = granular_index(index);
            fpart = index - ipart;
            x = granular_sample(envlist, (size_t)envsize, ipart);
            x1 = granular_sample(envlist, (size_t)envsize, ipart + 1);
            amp = x + (x1 - x) * fpart;

            if (ppos < self->lastppos[j])
            {
                self->start_pos[j] = pos;
                self->gsize[j] = dur[i] * self->base.sr * self->sr_scale;
            }

            self->lastppos[j] = ppos;

            // compute sampling
            index = ppos * self->gsize[j] + self->start_pos[j];

            if (index >= 0 && index < size)
            {
                ipart = granular_index(index);
                fpart = index - ipart;
                x = granular_sample(tablelist, (size_t)size, ipart);
                x1 = granular_sample(tablelist, (size_t)size, ipart + 1);
                val = x + (x1 - x) * fpart;
            }
            else
            {
                val = 0.0;
            }

            self->base.data[i] += (val * amp);
        }
    }
}

static void granulator_transform_iaa(asig_granulator *self)
{
    asig_sample val, x, x1, inc, index, fpart, amp, ppos;
    int i, j;
    ptrdiff_t ipart;

    const asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;

    const asig_sample *envlist = self->env->data;
    ptrdiff_t envsize = self->env->size;

    asig_sample pit = self->pitch;
    const asig_sample *pos = self->pos_stream->data;
    const asig_sample *dur = self->dur_stream->data;

    inc = pit * (1.0 / self->basedur) / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = 0.0;
        self->pointer_pos += inc;

        if (self->pointer_pos < 0.0)
        {
            self->pointer_pos += 1.0;
        }
        else if (self->pointer_pos >= 1.0)
        {
            self->pointer_pos -= 1.0;
        }

        if (self->pointer_pos < 0.0 || self->pointer_pos >= 1.0)
        {
            self->pointer_pos = fmod(self->pointer_pos, 1.0);
            if (self->pointer_pos < 0.0)
            {
                self->pointer_pos += 1.0;
            }

            /* Negative remainders can round up to the endpoint. */
            if (self->pointer_pos >= 1.0)
            {
                self->pointer_pos = 0.0;
            }

        }

        for (j = 0; j < self->ngrains; j++)
        {
            ppos = self->pointer_pos + self->gphase[j];

            if (ppos >= 1.0)
            {
                ppos -= 1.0;
            }

            // compute envelope
            index = ppos * envsize;
            ipart = granular_index(index);
            fpart = index - ipart;
            x = granular_sample(envlist, (size_t)envsize, ipart);
            x1 = granular_sample(envlist, (size_t)envsize, ipart + 1);
            amp = x + (x1 - x) * fpart;

            if (ppos < self->lastppos[j])
            {
                self->start_pos[j] = pos[i];
                self->gsize[j] = dur[i] * self->base.sr * self->sr_scale;
            }

            self->lastppos[j] = ppos;

            // compute sampling
            index = ppos * self->gsize[j] + self->start_pos[j];

            if (index >= 0 && index < size)
            {
                ipart = granular_index(index);
                fpart = index - ipart;
                x = granular_sample(tablelist, (size_t)size, ipart);
                x1 = granular_sample(tablelist, (size_t)size, ipart + 1);
                val = x + (x1 - x) * fpart;
            }
            else
            {
                val = 0.0;
            }

            self->base.data[i] += (val * amp);
        }
    }
}

static void granulator_transform_aaa(asig_granulator *self)
{
    asig_sample val, x, x1, inc, index, fpart, amp, ppos, frtosamps;
    int i, j;
    ptrdiff_t ipart;

    const asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;

    const asig_sample *envlist = self->env->data;
    ptrdiff_t envsize = self->env->size;

    const asig_sample *pit = self->pitch_stream->data;
    const asig_sample *pos = self->pos_stream->data;
    const asig_sample *dur = self->dur_stream->data;

    frtosamps = (1.0 / self->basedur) / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = 0.0;
        inc = pit[i] * frtosamps;
        self->pointer_pos += inc;

        if (self->pointer_pos < 0.0)
        {
            self->pointer_pos += 1.0;
        }
        else if (self->pointer_pos >= 1.0)
        {
            self->pointer_pos -= 1.0;
        }

        if (self->pointer_pos < 0.0 || self->pointer_pos >= 1.0)
        {
            self->pointer_pos = fmod(self->pointer_pos, 1.0);
            if (self->pointer_pos < 0.0)
            {
                self->pointer_pos += 1.0;
            }

            /* Negative remainders can round up to the endpoint. */
            if (self->pointer_pos >= 1.0)
            {
                self->pointer_pos = 0.0;
            }

        }

        for (j = 0; j < self->ngrains; j++)
        {
            ppos = self->pointer_pos + self->gphase[j];

            if (ppos >= 1.0)
            {
                ppos -= 1.0;
            }

            // compute envelope
            index = ppos * envsize;
            ipart = granular_index(index);
            fpart = index - ipart;
            x = granular_sample(envlist, (size_t)envsize, ipart);
            x1 = granular_sample(envlist, (size_t)envsize, ipart + 1);
            amp = x + (x1 - x) * fpart;

            if (ppos < self->lastppos[j])
            {
                self->start_pos[j] = pos[i];
                self->gsize[j] = dur[i] * self->base.sr * self->sr_scale;
            }

            self->lastppos[j] = ppos;

            // compute sampling
            index = ppos * self->gsize[j] + self->start_pos[j];

            if (index >= 0 && index < size)
            {
                ipart = granular_index(index);
                fpart = index - ipart;
                x = granular_sample(tablelist, (size_t)size, ipart);
                x1 = granular_sample(tablelist, (size_t)size, ipart + 1);
                val = x + (x1 - x) * fpart;
            }
            else
            {
                val = 0.0;
            }

            self->base.data[i] += (val * amp);
        }
    }
}

static void granulator_select_mode(asig_granulator *self)
{
    int procmode;
    procmode = (self->pitch_stream != NULL) + (self->pos_stream != NULL) * 10 + (self->dur_stream != NULL) * 100;

    switch (procmode)
    {
        case 0:
            self->process = granulator_transform_iii;
            break;

        case 1:
            self->process = granulator_transform_aii;
            break;

        case 10:
            self->process = granulator_transform_iai;
            break;

        case 11:
            self->process = granulator_transform_aai;
            break;

        case 100:
            self->process = granulator_transform_iia;
            break;

        case 101:
            self->process = granulator_transform_aia;
            break;

        case 110:
            self->process = granulator_transform_iaa;
            break;

        case 111:
            self->process = granulator_transform_aaa;
            break;
    }

}

static void process_callback(void *object)
{
    asig_granulator_process(object);
}

asig_status asig_granulator_set_grains(asig_granulator *self, int grains)
{
    if (!self || !self->base.data || grains <= 0 || grains > INT_MAX / 4 ||
        (size_t)grains > SIZE_MAX / sizeof(asig_sample) / 4)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    size_t stride = cache_plane_stride((size_t)grains);
    if (stride > SIZE_MAX / sizeof(asig_sample) / 4)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_sample *storage = self->base.allocator.alloc(
        self->base.allocator.context,
        stride * 4 * sizeof(asig_sample)
    );
    if (!storage)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    if (self->storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->storage);
    }

    self->storage = storage;
    self->ngrains = grains;
    self->start_pos = storage;
    self->gsize = storage + stride;
    self->gphase = storage + stride * 2;
    self->lastppos = storage + stride * 3;
    asig_granulator_restart(self);

    return ASIG_OK;
}

void asig_granulator_restart(asig_granulator *self)
{
    for (int i = 0; i < self->ngrains; i++)
    {
        asig_sample phase = (asig_sample)i / self->ngrains;
        if (self->random_state)
        {
            phase = phase * (1.0 + ((asig_random_uniform(self->random_state) * 2.0 - 1.0) * 0.01));
        }

        if (phase < 0)
        {
            phase = 0;
        }
        else if (phase >= 1)
        {
            phase -= 1;
        }

        self->gphase[i] = phase;
        self->start_pos[i] = self->gsize[i] = 0;
        self->lastppos[i] = 1;
    }
}

asig_status asig_granulator_init(
    asig_granulator *self,
    double sample_rate,
    int frames,
    const asig_table *table,
    const asig_table *env,
    int grains,
    asig_sample basedur,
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
        grains <= 0 ||
        !isfinite(basedur) ||
        basedur <= 0)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->ngrains = 8;
    self->basedur = 0.1;
    self->pointer_pos = 1.0;
    self->sr_scale = 1.0;
    self->pitch = 1;
    self->pos = 0.0;
    self->dur = 0.1;
    self->table = table;
    self->env = env;
    self->sr_scale = table->sampling_rate / self->base.sr;
    self->random_state = random_state;
    self->basedur = basedur;
    status = asig_granulator_set_grains(self, grains);
    if (status != ASIG_OK)
    {
        asig_granulator_destroy(self);

        return status;
    }
    granulator_select_mode(self);

    return ASIG_OK;
}

asig_status asig_granulator_init_from_server(
    asig_granulator *self,
    const asig_server *server,
    const asig_table *table,
    const asig_table *env,
    int grains,
    asig_sample basedur,
    uint32_t *random_state,
    const asig_allocator *allocator
)
{
    return asig_granulator_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        table,
        env,
        grains,
        basedur,
        random_state,
        allocator
    );
}

void asig_granulator_destroy(asig_granulator *self)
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

void asig_granulator_process(asig_granulator *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_granulator_set_table(asig_granulator *self, const asig_table *table)
{
    if (!self || !self->base.data || !granular_table_valid(table))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->table = table;

    return ASIG_OK;
}

asig_status asig_granulator_set_env(asig_granulator *self, const asig_table *env)
{
    if (!self || !self->base.data || !granular_table_valid(env))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->env = env;

    return ASIG_OK;
}

asig_status asig_granulator_set_pitch(asig_granulator *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->pitch = value;
    self->pitch_stream = source;
    granulator_select_mode(self);

    return ASIG_OK;
}

asig_status asig_granulator_set_pos(asig_granulator *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->pos = value;
    self->pos_stream = source;
    granulator_select_mode(self);

    return ASIG_OK;
}

asig_status asig_granulator_set_dur(asig_granulator *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->dur = value;
    self->dur_stream = source;
    granulator_select_mode(self);

    return ASIG_OK;
}

asig_status asig_granulator_set_basedur(asig_granulator *self, double value)
{
    asig_sample converted = (asig_sample)value;
    if (!self || !self->base.data || !isfinite(converted) || converted <= 0)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->basedur = converted;

    return ASIG_OK;
}
