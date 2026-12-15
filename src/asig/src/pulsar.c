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

#include "pulsar.h"
#include "oscillator_internal.h"

static void pulsar_readframes_iii(asig_pulsar *self)
{
    int i;
    asig_sample fr, ph, frac, invfrac, pos, scl_pos, t_pos, e_pos, fpart, tmp;
    double inc;
    ptrdiff_t ipart;
    asig_sample *tablelist = self->table->data;
    asig_sample *envlist = self->env->data;
    ptrdiff_t size = self->table->size;
    ptrdiff_t envsize = self->env->size;

    fr = self->freq;
    ph = self->phase;
    frac = _clip(self->frac);
    invfrac = 1.0 / frac;
    inc = fr / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->pointer_pos += inc;

        if (self->pointer_pos < 0)
        {
            self->pointer_pos = 1.0 + self->pointer_pos;
        }
        else if (self->pointer_pos >= 1.0)
        {
            self->pointer_pos -= 1.0;
        }

        pos = self->pointer_pos + ph;

        if (pos >= 1.0)
        {
            pos -= 1.0;
        }

        if (pos < frac)
        {
            scl_pos = pos * invfrac;
            t_pos = scl_pos * size;
            t_pos = Osc_clip(t_pos, size);
            ipart = oscillator_offset(t_pos);
            fpart = t_pos - ipart;
            tmp = (*self->interp_func_ptr)(tablelist, ipart, fpart, size);

            e_pos = scl_pos * envsize;
            e_pos = Osc_clip(e_pos, envsize);
            ipart = oscillator_offset(e_pos);
            fpart = e_pos - ipart;
            self->base.data[i] = tmp * (envlist[ipart] + (envlist[ipart + 1] - envlist[ipart]) * fpart);
        }
        else
        {
            self->base.data[i] = 0.0;
        }
    }
}

static void pulsar_readframes_aii(asig_pulsar *self)
{
    int i;
    asig_sample ph, frac, invfrac, pos, scl_pos, t_pos, e_pos, fpart, tmp, oneOnSr;
    double inc;
    ptrdiff_t ipart;
    asig_sample *tablelist = self->table->data;
    asig_sample *envlist = self->env->data;
    ptrdiff_t size = self->table->size;
    ptrdiff_t envsize = self->env->size;

    const asig_sample *fr = self->freq_stream->data;
    ph = self->phase;
    frac = _clip(self->frac);
    invfrac = 1.0 / frac;

    oneOnSr = 1.0 / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        inc = fr[i] * oneOnSr;
        self->pointer_pos += inc;

        if (self->pointer_pos < 0)
        {
            self->pointer_pos = 1.0 + self->pointer_pos;
        }
        else if (self->pointer_pos >= 1.0)
        {
            self->pointer_pos -= 1.0;
        }

        pos = self->pointer_pos + ph;

        if (pos >= 1.0)
        {
            pos -= 1.0;
        }

        if (pos < frac)
        {
            scl_pos = pos * invfrac;
            t_pos = scl_pos * size;
            t_pos = Osc_clip(t_pos, size);
            ipart = oscillator_offset(t_pos);
            fpart = t_pos - ipart;
            tmp = (*self->interp_func_ptr)(tablelist, ipart, fpart, size);

            e_pos = scl_pos * envsize;
            e_pos = Osc_clip(e_pos, envsize);
            ipart = oscillator_offset(e_pos);
            fpart = e_pos - ipart;
            self->base.data[i] = tmp * (envlist[ipart] + (envlist[ipart + 1] - envlist[ipart]) * fpart);
        }
        else
        {
            self->base.data[i] = 0.0;
        }
    }
}

static void pulsar_readframes_iai(asig_pulsar *self)
{
    int i;
    asig_sample fr, frac, invfrac, pos, scl_pos, t_pos, e_pos, fpart, tmp;
    double inc;
    ptrdiff_t ipart;
    asig_sample *tablelist = self->table->data;
    asig_sample *envlist = self->env->data;
    ptrdiff_t size = self->table->size;
    ptrdiff_t envsize = self->env->size;

    fr = self->freq;
    const asig_sample *ph = self->phase_stream->data;
    frac = _clip(self->frac);
    invfrac = 1.0 / frac;
    inc = fr / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->pointer_pos += inc;

        if (self->pointer_pos < 0)
        {
            self->pointer_pos = 1.0 + self->pointer_pos;
        }
        else if (self->pointer_pos >= 1.0)
        {
            self->pointer_pos -= 1.0;
        }

        pos = self->pointer_pos + ph[i];

        if (pos >= 1.0)
        {
            pos -= 1.0;
        }

        if (pos < frac)
        {
            scl_pos = pos * invfrac;
            t_pos = scl_pos * size;
            t_pos = Osc_clip(t_pos, size);
            ipart = oscillator_offset(t_pos);
            fpart = t_pos - ipart;
            tmp = (*self->interp_func_ptr)(tablelist, ipart, fpart, size);

            e_pos = scl_pos * envsize;
            e_pos = Osc_clip(e_pos, envsize);
            ipart = oscillator_offset(e_pos);
            fpart = e_pos - ipart;
            self->base.data[i] = tmp * (envlist[ipart] + (envlist[ipart + 1] - envlist[ipart]) * fpart);
        }
        else
        {
            self->base.data[i] = 0.0;
        }
    }
}

static void pulsar_readframes_aai(asig_pulsar *self)
{
    int i;
    asig_sample frac, invfrac, pos, scl_pos, t_pos, e_pos, fpart, tmp, oneOnSr;
    double inc;
    ptrdiff_t ipart;
    asig_sample *tablelist = self->table->data;
    asig_sample *envlist = self->env->data;
    ptrdiff_t size = self->table->size;
    ptrdiff_t envsize = self->env->size;

    const asig_sample *fr = self->freq_stream->data;
    const asig_sample *ph = self->phase_stream->data;
    frac = _clip(self->frac);
    invfrac = 1.0 / frac;

    oneOnSr = 1.0 / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        inc = fr[i] * oneOnSr;
        self->pointer_pos += inc;

        if (self->pointer_pos < 0)
        {
            self->pointer_pos = 1.0 + self->pointer_pos;
        }
        else if (self->pointer_pos >= 1.0)
        {
            self->pointer_pos -= 1.0;
        }

        pos = self->pointer_pos + ph[i];

        if (pos >= 1.0)
        {
            pos -= 1.0;
        }

        if (pos < frac)
        {
            scl_pos = pos * invfrac;
            t_pos = scl_pos * size;
            t_pos = Osc_clip(t_pos, size);
            ipart = oscillator_offset(t_pos);
            fpart = t_pos - ipart;
            tmp = (*self->interp_func_ptr)(tablelist, ipart, fpart, size);

            e_pos = scl_pos * envsize;
            e_pos = Osc_clip(e_pos, envsize);
            ipart = oscillator_offset(e_pos);
            fpart = e_pos - ipart;
            self->base.data[i] = tmp * (envlist[ipart] + (envlist[ipart + 1] - envlist[ipart]) * fpart);
        }
        else
        {
            self->base.data[i] = 0.0;
        }
    }
}

static void pulsar_readframes_iia(asig_pulsar *self)
{
    int i;
    asig_sample fr, ph, pos, curfrac, scl_pos, t_pos, e_pos, fpart, tmp;
    double inc;
    ptrdiff_t ipart;
    asig_sample *tablelist = self->table->data;
    asig_sample *envlist = self->env->data;
    ptrdiff_t size = self->table->size;
    ptrdiff_t envsize = self->env->size;

    fr = self->freq;
    ph = self->phase;
    const asig_sample *frac = self->frac_stream->data;
    inc = fr / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        curfrac = frac[i];
        self->pointer_pos += inc;

        if (self->pointer_pos < 0)
        {
            self->pointer_pos = 1.0 + self->pointer_pos;
        }
        else if (self->pointer_pos >= 1.0)
        {
            self->pointer_pos -= 1.0;
        }

        pos = self->pointer_pos + ph;

        if (pos >= 1.0)
        {
            pos -= 1.0;
        }

        if (pos < curfrac)
        {
            scl_pos = pos / curfrac;
            t_pos = scl_pos * size;
            t_pos = Osc_clip(t_pos, size);
            ipart = oscillator_offset(t_pos);
            fpart = t_pos - ipart;
            tmp = (*self->interp_func_ptr)(tablelist, ipart, fpart, size);

            e_pos = scl_pos * envsize;
            e_pos = Osc_clip(e_pos, envsize);
            ipart = oscillator_offset(e_pos);
            fpart = e_pos - ipart;
            self->base.data[i] = tmp * (envlist[ipart] + (envlist[ipart + 1] - envlist[ipart]) * fpart);
        }
        else
        {
            self->base.data[i] = 0.0;
        }
    }
}

static void pulsar_readframes_aia(asig_pulsar *self)
{
    int i;
    asig_sample ph, pos, curfrac, scl_pos, t_pos, e_pos, fpart, tmp, oneOnSr;
    double inc;
    ptrdiff_t ipart;
    asig_sample *tablelist = self->table->data;
    asig_sample *envlist = self->env->data;
    ptrdiff_t size = self->table->size;
    ptrdiff_t envsize = self->env->size;

    const asig_sample *fr = self->freq_stream->data;
    ph = self->phase;
    const asig_sample *frac = self->frac_stream->data;

    oneOnSr = 1.0 / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        curfrac = frac[i];
        inc = fr[i] * oneOnSr;
        self->pointer_pos += inc;

        if (self->pointer_pos < 0)
        {
            self->pointer_pos = 1.0 + self->pointer_pos;
        }
        else if (self->pointer_pos >= 1.0)
        {
            self->pointer_pos -= 1.0;
        }

        pos = self->pointer_pos + ph;

        if (pos >= 1.0)
        {
            pos -= 1.0;
        }

        if (pos < curfrac)
        {
            scl_pos = pos / curfrac;
            t_pos = scl_pos * size;
            t_pos = Osc_clip(t_pos, size);
            ipart = oscillator_offset(t_pos);
            fpart = t_pos - ipart;
            tmp = (*self->interp_func_ptr)(tablelist, ipart, fpart, size);

            e_pos = scl_pos * envsize;
            e_pos = Osc_clip(e_pos, envsize);
            ipart = oscillator_offset(e_pos);
            fpart = e_pos - ipart;
            self->base.data[i] = tmp * (envlist[ipart] + (envlist[ipart + 1] - envlist[ipart]) * fpart);
        }
        else
        {
            self->base.data[i] = 0.0;
        }
    }
}

static void pulsar_readframes_iaa(asig_pulsar *self)
{
    int i;
    asig_sample fr, pos, curfrac, scl_pos, t_pos, e_pos, fpart, tmp;
    double inc;
    ptrdiff_t ipart;
    asig_sample *tablelist = self->table->data;
    asig_sample *envlist = self->env->data;
    ptrdiff_t size = self->table->size;
    ptrdiff_t envsize = self->env->size;

    fr = self->freq;
    const asig_sample *ph = self->phase_stream->data;
    const asig_sample *frac = self->frac_stream->data;
    inc = fr / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        curfrac = frac[i];
        self->pointer_pos += inc;

        if (self->pointer_pos < 0)
        {
            self->pointer_pos = 1.0 + self->pointer_pos;
        }
        else if (self->pointer_pos >= 1.0)
        {
            self->pointer_pos -= 1.0;
        }

        pos = self->pointer_pos + ph[i];

        if (pos >= 1.0)
        {
            pos -= 1.0;
        }

        if (pos < curfrac)
        {
            scl_pos = pos / curfrac;
            t_pos = scl_pos * size;
            t_pos = Osc_clip(t_pos, size);
            ipart = oscillator_offset(t_pos);
            fpart = t_pos - ipart;
            tmp = (*self->interp_func_ptr)(tablelist, ipart, fpart, size);

            e_pos = scl_pos * envsize;
            e_pos = Osc_clip(e_pos, envsize);
            ipart = oscillator_offset(e_pos);
            fpart = e_pos - ipart;
            self->base.data[i] = tmp * (envlist[ipart] + (envlist[ipart + 1] - envlist[ipart]) * fpart);
        }
        else
        {
            self->base.data[i] = 0.0;
        }
    }
}

static void pulsar_readframes_aaa(asig_pulsar *self)
{
    int i;
    asig_sample pos, curfrac, scl_pos, t_pos, e_pos, fpart, tmp, oneOnSr;
    double inc;
    ptrdiff_t ipart;
    asig_sample *tablelist = self->table->data;
    asig_sample *envlist = self->env->data;
    ptrdiff_t size = self->table->size;
    ptrdiff_t envsize = self->env->size;

    const asig_sample *fr = self->freq_stream->data;
    const asig_sample *ph = self->phase_stream->data;
    const asig_sample *frac = self->frac_stream->data;

    oneOnSr = 1.0 / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        curfrac = frac[i];
        inc = fr[i] * oneOnSr;
        self->pointer_pos += inc;

        if (self->pointer_pos < 0)
        {
            self->pointer_pos = 1.0 + self->pointer_pos;
        }
        else if (self->pointer_pos >= 1.0)
        {
            self->pointer_pos -= 1.0;
        }

        pos = self->pointer_pos + ph[i];

        if (pos >= 1.0)
        {
            pos -= 1.0;
        }

        if (pos < curfrac)
        {
            scl_pos = pos / curfrac;
            t_pos = scl_pos * size;
            t_pos = Osc_clip(t_pos, size);
            ipart = oscillator_offset(t_pos);
            fpart = t_pos - ipart;
            tmp = (*self->interp_func_ptr)(tablelist, ipart, fpart, size);

            e_pos = scl_pos * envsize;
            e_pos = Osc_clip(e_pos, envsize);
            ipart = oscillator_offset(e_pos);
            fpart = e_pos - ipart;
            self->base.data[i] = tmp * (envlist[ipart] + (envlist[ipart + 1] - envlist[ipart]) * fpart);
        }
        else
        {
            self->base.data[i] = 0.0;
        }
    }
}

static void select_mode(asig_pulsar *self)
{
    if (self->freq_stream == NULL && self->phase_stream == NULL && self->frac_stream == NULL)
    {
        self->process = pulsar_readframes_iii;
    }

    if (self->freq_stream != NULL && self->phase_stream == NULL && self->frac_stream == NULL)
    {
        self->process = pulsar_readframes_aii;
    }

    if (self->freq_stream == NULL && self->phase_stream != NULL && self->frac_stream == NULL)
    {
        self->process = pulsar_readframes_iai;
    }

    if (self->freq_stream != NULL && self->phase_stream != NULL && self->frac_stream == NULL)
    {
        self->process = pulsar_readframes_aai;
    }

    if (self->freq_stream == NULL && self->phase_stream == NULL && self->frac_stream != NULL)
    {
        self->process = pulsar_readframes_iia;
    }

    if (self->freq_stream != NULL && self->phase_stream == NULL && self->frac_stream != NULL)
    {
        self->process = pulsar_readframes_aia;
    }

    if (self->freq_stream == NULL && self->phase_stream != NULL && self->frac_stream != NULL)
    {
        self->process = pulsar_readframes_iaa;
    }

    if (self->freq_stream != NULL && self->phase_stream != NULL && self->frac_stream != NULL)
    {
        self->process = pulsar_readframes_aaa;
    }

}

static void process_callback(void *object)
{
    asig_pulsar_process(object);
}

asig_status asig_pulsar_init(
    asig_pulsar *self,
    double sample_rate,
    int frames,
    const asig_table *table,
    const asig_table *env,
    int interp,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!oscillator_table_valid(table) || !oscillator_table_valid(env) || interp < 0 || interp > 4)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->table = table;
    self->env = env;
    self->freq = 100;
    self->phase = 0;
    self->frac = 0.5;
    self->pointer_pos = 0.;
    asig_pulsar_set_interp(self, interp);
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_pulsar_init_from_server(
    asig_pulsar *self,
    const asig_server *server,
    const asig_table *table,
    const asig_table *env,
    int interp,
    const asig_allocator *allocator
)
{
    return asig_pulsar_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        table,
        env,
        interp,
        allocator
    );
}

void asig_pulsar_process(asig_pulsar *self)
{
    if (oscillator_table_valid(self->table) && oscillator_table_valid(self->env))
    {
        self->process(self);
    }
    else
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
    }

    self->base.postprocess(&self->base);
}

void asig_pulsar_destroy(asig_pulsar *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_pulsar_set_table(asig_pulsar *self, const asig_table *table)
{
    if (!self || !self->base.data || !oscillator_table_valid(table))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->table = table;

    return ASIG_OK;
}

asig_status asig_pulsar_set_env(asig_pulsar *self, const asig_table *env)
{
    if (!self || !self->base.data || !oscillator_table_valid(env))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->env = env;

    return ASIG_OK;
}

asig_status asig_pulsar_set_freq(asig_pulsar *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = value;
    self->freq_stream = source;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_pulsar_set_phase(asig_pulsar *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->phase = value;
    self->phase_stream = source;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_pulsar_set_frac(asig_pulsar *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->frac = value;
    self->frac_stream = source;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_pulsar_set_interp(asig_pulsar *self, int value)
{
    if (!self || !self->base.data || value < 0 || value > 4)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->interp = value == 0 ? 2 : value;
    self->interp_func_ptr = self->interp == 1 ? asig_interpolate_nointerp :
        self->interp == 2 ? asig_interpolate_linear :
        self->interp == 3 ? asig_interpolate_cosine : asig_interpolate_cubic;

    return ASIG_OK;
}
